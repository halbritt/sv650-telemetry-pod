#include "tire_controller.h"
#include <string.h>

enum { CON=0, NBTCFG=4, TBC=0x10, TSCON=0x14, INTREG=0x1c,
       FIFOCON=0x5c, FIFOSTA=0x60, FIFOUA=0x64, FLTCON=0x1d0, FLTOBJ=0x1f0,
       RAM=0x400, OSC=0xe00, IOCON=0xe04, CRCFLAGS=0xe0a, ECCCON=0xe0c, ECCSTAT=0xe10 };
static uint16_t checksum(const uint8_t *p,size_t size)
{
    uint16_t crc=0xffff;
    for(size_t i=0;i<size;i++){
        crc^=(uint16_t)p[i]<<8;
        for(unsigned j=0;j<8;j++) crc=(uint16_t)((crc<<1)^((crc&0x8000)?0x8005:0));
    }
    return crc;
}
static bool read_crc(const tire_bus_t *bus,unsigned addr,uint8_t *dst,unsigned n)
{
    // All caller ranges fit in one SFR region or one aligned RAM object.
    uint8_t tx[25]={0xb0|(addr>>8),addr,addr>=RAM && addr<0xc00?n/4:n},rx[25];
    if(n>20)return false;
    for(unsigned i=0;i<3;i++){
        if(!bus->exchange(tx,rx,n+5))return false;
        memcpy(rx,tx,3);
        if(checksum(rx,n+3)==((unsigned)rx[n+3]<<8|rx[n+4])){
            memcpy(dst,rx+3,n);return true;
        }
    }
    return false;
}
static bool safe_byte(const tire_bus_t *bus,unsigned addr,uint8_t value)
{
    uint8_t tx[5]={0xc0|(addr>>8),addr,value},rx[5];
    unsigned crc=checksum(tx,3);tx[3]=crc>>8;tx[4]=crc;
    return bus->exchange(tx,rx,sizeof(tx));
}
static uint32_t le32(const uint8_t *p)
{
    return p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;
}
static bool setting(const tire_bus_t *bus,unsigned addr,uint32_t value,unsigned n)
{
    uint8_t expected[4],actual[4];
    for(unsigned i=0;i<n;i++){
        expected[i]=(uint8_t)(value>>(8*i));
        if(!safe_byte(bus,addr+i,expected[i]))return false;
    }
    return read_crc(bus,addr,actual,n) && memcmp(expected,actual,n)==0;
}
static bool mode(const tire_bus_t *bus,uint8_t desired)
{
    if(!safe_byte(bus,CON+3,desired))return false;
    for(unsigned i=0;i<50;i++){
        uint8_t current=0;
        if(read_crc(bus,CON+2,&current,1) && current>>5==desired)return true;
        bus->delay_us(1000);
    }
    return false;
}
bool tire_configure(const tire_bus_t *bus)
{
    uint8_t reset[2]={0},reply[37],ready=0;
    if(!safe_byte(bus,IOCON+1,0) || !mode(bus,4) || !bus->exchange(reset,reply,2))return false;
    bus->delay_us(3000);
    if(!read_crc(bus,OSC+1,&ready,1) || !(ready&4) || !read_crc(bus,OSC,&ready,1) || (ready&0x15))return false;
    if(!setting(bus,IOCON+1,0,1) || !setting(bus,IOCON+3,0x43,1) ||
       !setting(bus,IOCON,2,1) || !setting(bus,ECCCON,7,1))return false;
    uint8_t zeros[37]={0};
    for(unsigned a=RAM;a<RAM+2048;a+=32){
        zeros[0]=0xa0|(a>>8);zeros[1]=a;zeros[2]=8; // Eight aligned RAM words.
        unsigned crc=checksum(zeros,35);zeros[35]=crc>>8;zeros[36]=crc;
        if(!bus->exchange(zeros,reply,sizeof(zeros)))return false;
    }
    // OPMOD is read-only; clear TXQ and TEF while remaining in configuration mode.
    if(!safe_byte(bus,CON+2,0) || !read_crc(bus,CON+2,&ready,1) || (ready&0xf8)!=0x80 ||
       !setting(bus,NBTCFG,0x001e0707,4) || !setting(bus,TSCON,0x10013,4) ||
       !setting(bus,FIFOCON,0x29,1) || !setting(bus,FIFOCON+3,31,1))return false;
    for(unsigned f=0;f<2;f++){
        if(!setting(bus,FLTCON+f,0,1) || !setting(bus,FLTOBJ+8*f,0x310+64*f,4) ||
           !setting(bus,FLTOBJ+8*f+4,0x400007fc,4) || !setting(bus,FLTCON+f,1,1) || !setting(bus,FLTCON+f,0x81,1))return false;
    }
    if(!setting(bus,INTREG+2,0x0902,2) || !read_crc(bus,ECCSTAT,&ready,1) || (ready&6) ||
       !read_crc(bus,CRCFLAGS,&ready,1) || (ready&3) || !mode(bus,6))return false;
    return setting(bus,IOCON+1,1,1);
}
tire_result_t tire_next(const tire_bus_t *bus,pod_event_t *out)
{
    uint8_t flags[2],status,ua[4],obj[20],clock[4],fault;
    if(!read_crc(bus,INTREG,flags,2))return TIRE_IO;
    if(flags[1]&1)return TIRE_ECC;
    if(flags[1]&8)return TIRE_OVERFLOW;
    if(flags[1]&0x30)return TIRE_BUS_ERROR;
    if(!(flags[0]&2))return TIRE_EMPTY;
    if(!read_crc(bus,FIFOSTA,&status,1))return TIRE_IO;
    if(status&8)return TIRE_OVERFLOW;
    if(!(status&1))return TIRE_EMPTY;
    if(!read_crc(bus,FIFOUA,ua,4))return TIRE_IO;
    uint32_t offset=le32(ua);
    if(offset>=32*20 || offset%20)return TIRE_IO;
    if(!read_crc(bus,RAM+offset,obj,20) || !read_crc(bus,ECCSTAT,&fault,1))return TIRE_IO;
    if(fault&6)return TIRE_ECC;
    uint64_t start=bus->now_us();
    if(!read_crc(bus,TBC,clock,4))return TIRE_IO;
    uint64_t end=bus->now_us(),mid=start+(end-start)/2;
    uint32_t age=le32(clock)-le32(obj+8);
    if(end-start>2000 || age>1000000 || age>mid)return TIRE_CLOCK;
    // Do not retry a consume command with uncertain completion.
    if(!safe_byte(bus,FIFOCON+1,1) || !read_crc(bus,CRCFLAGS,&fault,1) || (fault&3))return TIRE_IO;
    unsigned id=le32(obj)&0x7ff;
    if(obj[4]!=8 || ((id&0x7fc)!=0x310 && (id&0x7fc)!=0x350))return TIRE_INVALID;
    *out=(pod_event_t){.time_us=mid-age,.id=id,.type=POD_TIRE,.length=12};
    memcpy(out->data,obj+8,12);
    for(unsigned i=0;i<4;i++){
        unsigned code=((unsigned)obj[12+2*i]<<8)|obj[13+2*i];
        if(code>=1600 && code<=5000)out->flags|=1u<<i;
    }
    return TIRE_FRAME;
}

unsigned tire_missing_groups(const uint64_t last[8],uint64_t now)
{
    unsigned missing=0;
    for(unsigned i=0;i<8;i++){
        if(!last[i] || now-last[i]>250000)missing|=1u<<i;
    }
    return missing;
}
