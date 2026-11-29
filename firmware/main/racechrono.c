#include "racechrono.h"
#include <string.h>
static uint32_t little(const uint8_t *p)
{
    return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}
static void big(uint8_t *out,uint32_t n,unsigned width)
{
    for(unsigned i=width;i>0;i--){out[i-1]=n&255;n>>=8;}
}
static int days(int y,int m)
{
    static const int lengths[]={31,28,31,30,31,30,31,31,30,31,30,31};
    return lengths[m-1]+(m==2 && y%4==0 && (y%100!=0 || y%400==0));
}
// M9 nano can be negative at the start of an hour or day. Normalize the civil
// date before producing RaceChrono's two linked characteristics.
static bool utc(const uint8_t *p,uint32_t *hour,uint32_t *ticks)
{
    int y=p[4]+256*p[5],m=p[6],d=p[7],h=p[8],minutes=p[9],s=p[10];
    int32_t ns=(int32_t)little(p+16);
    if ((p[11]&7)!=7 || y<2000 || y>2234 || m<1 || m>12 || d<1 || d>days(y,m) ||
        h>=24 || minutes>=60 || s>=60 || ns < -1000000000 || ns > 1000000000) return false;
    int64_t total=((int64_t)minutes*60+s)*1000000000LL+ns;
    const int64_t unit=3600000000000LL;
    if(total<0){
        total+=unit;
        if(--h<0){h=23;if(--d<1){if(--m<1){m=12;--y;}d=days(y,m);}}
    }else if(total>=unit){
        total-=unit;
        if(++h==24){h=0;if(++d>days(y,m)){d=1;if(++m==13){m=1;++y;}}}
    }
    if(y<2000)return false;
    *hour=(uint32_t)((y-2000)*8928+(m-1)*744+(d-1)*24+h);
    *ticks=(uint32_t)(total/2000000);
    return *hour < (1U<<21);
}
static uint16_t altitude(int32_t mm)
{
    int64_t biased=(int64_t)mm+500000;
    if(biased<0)return UINT16_MAX;
    int64_t tenth=(biased+50)/100,whole=(biased+500)/1000;
    if(tenth<=32767)return tenth;
    return whole<32767 ? 0x8000|whole : UINT16_MAX;
}
static uint16_t speed(int32_t mmps)
{
    if(mmps<0)return UINT16_MAX;
    int64_t base=(int64_t)mmps*36;
    int64_t hundredths=(base+50)/100,tenths=(base+500)/1000;
    if(hundredths<=32767)return hundredths;
    return tenths<32767 ? 0x8000|tenths : UINT16_MAX;
}
bool rc_gps(const uint8_t p[92],rc_clock_t *clock,uint8_t main[20],uint8_t time[3])
{
    uint32_t hour,ticks;
    if(!utc(p,&hour,&ticks))return false;
    if(clock->have_hour && hour!=clock->hour)clock->sync=(clock->sync+1)&7;
    clock->hour=hour; clock->have_hour=true;
    big(time,(clock->sync<<21)|hour,3);
    big(main,(clock->sync<<21)|ticks,3);
    bool fix=(p[21]&1) && (p[20]==2 || p[20]==3 || p[20]==4);
    bool llh=fix && !(p[78]&1);
    unsigned quality=fix ? (p[21]&2 ? 2 : 1) : 0;
    main[3]=(quality<<6)|(p[23]<63?p[23]:63);
    big(main+4,llh?little(p+28):INT32_MAX,4);
    big(main+8,llh?little(p+24):INT32_MAX,4);
    big(main+12,llh && p[20]!=2?altitude((int32_t)little(p+36)):UINT16_MAX,2);
    big(main+14,fix?speed((int32_t)little(p+60)):UINT16_MAX,2);
    int64_t course=(int32_t)little(p+64);
    uint16_t bearing=UINT16_MAX;
    if(fix && course>=-36000000 && course<=36000000)
        bearing=((course+36000000+500)/1000)%36000;
    big(main+16,bearing,2);main[18]=main[19]=255;
    return true;
}
size_t rc_can(uint32_t id,const uint8_t *data,size_t n,uint8_t out[20])
{
    if(!n || n>8 || id>0x1fffffff)return 0;
    for(unsigned i=0;i<4;i++)out[i]=(id>>(8*i))&255;
    memcpy(out+4,data,n);return 4+n;
}
static rc_rule_t *rule(rc_filter_t *f,uint32_t id,bool create)
{
    rc_rule_t *free_slot=NULL;
    for(unsigned i=0;i<64;++i){
        rc_rule_t *r=&f->rules[i];
        if(r->used && r->id==id)return r;
        if(!r->used && !free_slot)free_slot=r;
    }
    if(!create)return NULL;
    // Under allow-all, reuse an entry only once its interval has already elapsed
    // (rc_due handles eviction). Explicit subscriptions never silently displace one another.
    if(free_slot)*free_slot=(rc_rule_t){.used=true,.id=id,.ms=f->ms};
    return free_slot;
}
bool rc_configure(rc_filter_t *f,const uint8_t *p,size_t n)
{
    if(n==1 && p[0]==0){memset(f,0,sizeof(*f));return true;}
    if(n==3 && p[0]==1){
        memset(f,0,sizeof(*f));f->all=true;f->ms=256*p[1]+p[2];return true;
    }
    if(n!=7 || p[0]!=2)return false;
    uint32_t id=((uint32_t)p[3]<<24)|((uint32_t)p[4]<<16)|((uint32_t)p[5]<<8)|p[6];
    if(id>0x1fffffff)return false;
    rc_rule_t *r=rule(f,id,true);
    if(!r)return false;
    r->ms=256*p[1]+p[2];r->sent=false;return true;
}
rc_rule_t *rc_due(rc_filter_t *f,uint32_t id,uint64_t us)
{
    rc_rule_t *r=rule(f,id,f->all);
    if(!r && f->all){
        for(unsigned i=0;i<64;i++){
            rc_rule_t *old=&f->rules[i];
            if(us>=old->last && us-old->last>=(uint64_t)old->ms*1000 && old->ms==f->ms){
                *old=(rc_rule_t){.used=true,.id=id,.ms=f->ms};r=old;break;
            }
        }
    }
    if(!r || (r->sent && (us<r->last || us-r->last<(uint64_t)r->ms*1000)))return NULL;
    return r;
}
