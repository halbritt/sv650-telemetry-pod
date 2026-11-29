// Native harness for the target's writer and the unmodified ESP-IDF FatFs core.
// Its disk is a regular file. A forced process exit simulates loss of all RAM.
#define _FILE_OFFSET_BITS 64
#include "ff.h"
#include "diskio.h"
#include "log_writer.h"
#include "ubx.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <zlib.h>

PARTITION VolToPart[FF_VOLUMES] = {{0,0}};
static int disk;
static uint32_t sectors, sector_writes, cut_at, cut_bytes;
static bool supply = true;
static FIL file;
void *ff_memalloc(size_t n) {return malloc(n);}
void ff_memfree(void *p) {free(p);}
DWORD get_fattime(void) {return (46U<<25)|(1U<<21)|(1U<<16);}
DSTATUS disk_status(BYTE n) {return n?STA_NOINIT:0;}
DSTATUS disk_initialize(BYTE n) {return disk_status(n);}
DRESULT disk_ioctl(BYTE n, BYTE command, void *out) {
    if (n) return RES_PARERR;
    switch(command) {
    case GET_SECTOR_COUNT: *(LBA_t*)out=sectors; return RES_OK;
    case GET_SECTOR_SIZE: *(WORD*)out=512; return RES_OK;
    case GET_BLOCK_SIZE: *(DWORD*)out=1; return RES_OK;
    case CTRL_SYNC: return RES_OK; // pwrite has reached the modeled medium
    default: return RES_PARERR;
    }
}
DRESULT disk_read(BYTE n,BYTE *buf,LBA_t at,UINT count) {
    size_t size=(size_t)512*count;
    return !n && at<sectors && count<=sectors-at &&
        pread(disk,buf,size,(off_t)at*512)==(ssize_t)size?RES_OK:RES_ERROR;
}
DRESULT disk_write(BYTE n,const BYTE *buf,LBA_t at,UINT count) {
    if(n || at>=sectors || count>sectors-at) return RES_ERROR;
    if (!cut_at || sector_writes + count < cut_at) {
        sector_writes+=count; size_t size=(size_t)count*512;
        return pwrite(disk,buf,size,(off_t)at*512)==(ssize_t)size?RES_OK:RES_ERROR;
    }
    for (UINT i=0;i<count;i++) {
        bool stop=++sector_writes==cut_at; unsigned len=stop?cut_bytes:512;
        assert(len<=512);
        if(pwrite(disk,buf+512*i,len,(off_t)(at+i)*512)!=len) return RES_ERROR;
        if(stop) _exit(77);
    }
    return RES_OK;
}
static bool voltage(void *ctx) {(void)ctx;return supply;}
static bool put(void *ctx,const uint8_t *p,size_t n) {
    UINT wrote=0;(void)ctx;return f_write(&file,p,n,&wrote)==FR_OK && wrote==n;
}
static bool flush(void *ctx) {(void)ctx;return f_sync(&file)==FR_OK;}
static uint64_t le(const uint8_t *s,int n) {
    uint64_t x=0;while(n) x=(x<<8)|s[--n];return x;
}
// 200 scans/s and eight distinct CAN IDs at 100 frames/s each, all with real timestamps
// on a virtual 1 kHz timeline. Payloads are deterministic and visibly synthetic.
static pod_event_t adc_can(uint64_t i) {
    pod_event_t e={.time_us=i*1000};
    if(i%5==0) {
        e.type=POD_ANALOG;e.length=16;
        for(unsigned c=0;c<8;c++) {uint16_t v=(i/5+c*17)&4095;e.data[2*c]=v;e.data[2*c+1]=v>>8;}
    } else {
        e.type=POD_CAN;e.id=0x200+(i-(i/5+1))%8;e.flags=8U<<8;e.length=8;
        for(unsigned j=0;j<8;j++) e.data[j]=(uint8_t)(i+j);
    }
    return e;
}
// One second of the mixed timing pattern, repeated with fresh values every second.
static struct {unsigned ms,kind;} pattern[1276];
static bool mixed,chassis_load;
static pod_event_t workload[3000];
static unsigned workload_count;
static void read_workload(const char *path) {
    FILE *f=fopen(path,"rb");assert(f);
    uint8_t p[32];size_t got;
    while((got=fread(p,1,32,f))>0){
        unsigned i=workload_count++;assert(got==32 && i<3000);
        workload[i]=(pod_event_t){.time_us=le(p,8),.type=p[8],.length=p[9],.flags=le(p+10,2),.id=le(p+12,4)};
        memcpy(workload[i].data,p+16,16);
        assert(workload[i].time_us<1000000 && (!i || workload[i].time_us>=workload[i-1].time_us));
    }
    assert(workload_count && !ferror(f));fclose(f);
}
static void init_pattern(void) {
    unsigned n=0;
    for (unsigned ms=0;ms<1000;++ms) {
        pattern[n++]=(typeof(*pattern)){ms,0};
        if(ms%10==0)pattern[n++]=(typeof(*pattern)){ms,1};
        if(ms%10==5)pattern[n++]=(typeof(*pattern)){ms,2};
        if(ms==0)pattern[n++]=(typeof(*pattern)){ms,3};
        if(ms%40==0)for(unsigned j=0;j<3;j++)pattern[n++]=(typeof(*pattern)){ms,4+j};
    }
    assert(n==1276);
}
static pod_event_t sample(uint64_t i) {
    if(chassis_load){
        unsigned sec=i/workload_count;pod_event_t e=workload[i%workload_count];
        // This wheel stress fixture repeats 15 kHz front and 11 kHz rear.
        if(e.type==POD_WHEEL_SAMPLE){
            assert(e.id<2 && e.length==16);
            uint32_t count=(uint32_t)le(e.data,4)+sec*(e.id==0?15000U:11000U);
            for(unsigned b=0;b<4;b++)e.data[b]=(uint8_t)(count>>(8*b));
        }
        if(e.type==POD_TIRE){uint32_t stamp=(uint32_t)le(e.data,4)+sec*1000000U;
            for(unsigned b=0;b<4;b++)e.data[b]=(uint8_t)(stamp>>(8*b));}
        e.time_us+=(uint64_t)sec*1000000;
        if(e.type>=POD_GNSS_POSITION && e.type<=POD_GNSS_TIME)e.id=(e.id+1000ULL*sec)%UBX_WEEK_MS;
        if(e.type==POD_GNSS_TIME){e.data[4]=8+sec/3600;e.data[5]=(sec/60)%60;e.data[6]=sec%60;}
        if(e.type==POD_GNSS_PPS)e.id+=sec;
        return e;
    }
    if(!mixed)return adc_can(i);
    uint64_t sec=i/1276;
    unsigned ms=pattern[i%1276].ms,kind=pattern[i%1276].kind;
    uint64_t total=sec*1000+ms;
    if(kind==0)return adc_can(total);
    pod_event_t e={.time_us=total*1000};
    if(kind==1 || kind==2){e.type=POD_WHEEL;e.id=kind-1;return e;}
    if(kind==3){e.type=POD_GNSS_PPS;e.id=sec+1;return e;}
    uint8_t p[92]={0};
    uint32_t tow=total%UBX_WEEK_MS;
    for(int j=0;j<4;j++)p[j]=(uint8_t)(tow>>(j*8));
    p[4]=0xea;p[5]=7;p[6]=11;p[7]=24;p[8]=sec/3600;p[9]=(sec/60)%60;p[10]=sec%60;
    p[11]=7;p[20]=3;p[21]=1;p[23]=10;
    uint32_t ns=ms*1000000U;
    for(int j=0;j<4;j++)p[16+j]=(uint8_t)(ns>>(j*8));
    for(unsigned j=24;j<76;j++)p[j]=(uint8_t)(j+sec);
    pod_event_t nav[3];assert(ubx_events(p,e.time_us,nav));return nav[kind-4];
}
static void name(char *out,unsigned idx) {assert(idx<10000000);sprintf(out,"L%07u.BIN",idx);}
static bool start(pod_writer_t *w,unsigned idx,uint64_t now) {
    char fn[16];name(fn,idx);
    if(f_open(&file,fn,FA_WRITE|FA_CREATE_NEW)!=FR_OK) return false;
    pod_writer_begin(w,(pod_io_t){.available=voltage,.write=put,.sync=flush},0xf0010000ULL+idx,now);
    pod_event_t e={.type=POD_START,.id=idx,.time_us=now};
    return pod_writer_add(w,&e) && pod_writer_tick(w,now,true);
}
static int record(unsigned idx,uint64_t n,const char *action) {
    pod_writer_t w;uint64_t i=0;unsigned files=1;
    if(!start(&w,idx,0)) return 3;
    for(;i<n;i++) {
        pod_event_t e=sample(i);
        if(!pod_writer_add(&w,&e) || !pod_writer_tick(&w,e.time_us,false)) break;
        if(w.page.seq>=131072) {
            if(!pod_writer_tick(&w,e.time_us,true) || f_close(&file)!=FR_OK || !start(&w,++idx,e.time_us))break;
            files++;
        }
    }
    if(!strcmp(action,"power-low")) {
        uint32_t before=sector_writes;supply=false;
        assert(!pod_writer_tick(&w,n*1000,true));supply=true;
        pod_event_t e=sample(n);assert(!pod_writer_add(&w,&e) && before==sector_writes);
        printf("latched %" PRIu64 " %u\n",i,before);return 0;
    }
    if(i!=n || !pod_writer_tick(&w,sample(n).time_us,true)) {
        uint32_t before=sector_writes;pod_event_t e=sample(n);
        assert(!pod_writer_add(&w,&e) && sector_writes==before);
        printf("stopped %" PRIu64 " %u\n",i,sector_writes);return 4;
    }
    if(f_close(&file)!=FR_OK) return 5;
    printf("ok %" PRIu64 " %u %u\n",i,files,sector_writes);return 0;
}
static int readlogs(unsigned idx,bool dump,bool prefix) {
    uint64_t events=0,total=0;unsigned files=0;
    for(;;idx++) {
        char fn[16];name(fn,idx);FRESULT opened=f_open(&file,fn,FA_READ);
        if(opened==FR_NO_FILE)break;
        if(opened!=FR_OK)return 6;
        uint32_t seq=0;uint8_t buf[512];UINT got;
        for(;;seq++) {
            if(f_read(&file,buf,sizeof(buf),&got)!=FR_OK)return 7;
            if(!got)break;
            if(dump) {assert(fwrite(buf,1,got,stdout)==got);continue;}
            if(got!=512 || memcmp(buf,"SVLG",4) || buf[4]!=1 || !buf[5] || buf[5]>15 ||
               le(buf+8,8)!=0xf0010000ULL+idx || le(buf+16,4)!=seq ||
               le(buf+508,4)!=crc32(0,buf,508)) {if(prefix)break;return 8;}
            for(int j=0;j<buf[5];j++) {
                uint8_t *p=buf+24+j*32;
                if(!seq && !j) {if(p[8]!=POD_START || le(p+12,4)!=idx) return 9;continue;}
                pod_event_t e=sample(events);
                if(le(p,8)!=e.time_us || p[8]!=e.type || p[9]!=e.length || le(p+10,2)!=e.flags ||
                    le(p+12,4)!=e.id || memcmp(p+16,e.data,16))return 10;
                events++;
            }
            total+=512;
        }
        if(f_close(&file)!=FR_OK) return 11;
        files++;
        if(dump || prefix)break;
    }
    if(!dump)printf("read %" PRIu64 " %" PRIu64 " %u\n",events,total,files);
    return 0;
}
int main(int argc,char **argv) {
    assert(argc>=4);
    struct stat st;assert(!stat(argv[1],&st) && S_ISREG(st.st_mode));
    disk=open(argv[1],O_RDWR);assert(disk>=0);
    sectors=st.st_size/512;FATFS fs;
    if(f_mount(&fs,"0:",1)!=FR_OK) return 2;
    chassis_load=!strcmp(argv[2],"chassis-record") || !strcmp(argv[2],"chassis-verify");
    if(chassis_load){assert(argc>=5);read_workload(argv[argc-1]);argc--;}
    mixed=!strcmp(argv[2],"mixed-record") || !strcmp(argv[2],"mixed-verify");
    if(mixed)init_pattern();
    if(!strcmp(argv[2],"chassis-record") || !strcmp(argv[2],"mixed-record") || !strcmp(argv[2],"record") || !strcmp(argv[2],"power-low")) {
        assert(argc>=5);if(argc>5) {assert(argc==7);cut_at=atoi(argv[5]);cut_bytes=atoi(argv[6]);}
        return record(atoi(argv[3]),strtoull(argv[4],NULL,10),argv[2]);
    }
    assert(!strcmp(argv[2],"chassis-verify") || !strcmp(argv[2],"mixed-verify") || !strcmp(argv[2],"verify") || !strcmp(argv[2],"prefix") || !strcmp(argv[2],"dump"));
    return readlogs(atoi(argv[3]),!strcmp(argv[2],"dump"),!strcmp(argv[2],"prefix"));
}
