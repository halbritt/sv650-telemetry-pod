#include "chassis.h"
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static void word(uint8_t *p,int v){p[0]=(uint16_t)v;p[1]=(uint16_t)v>>8;}
static int adc_count(const pod_event_t *a,int i){return a->data[2*i]|(a->data[2*i+1]<<8);}
bool travel_config(travel_cal_t *c,const char *s)
{
    travel_cal_t val={0};
    for(int i=0;i<4;i++){
        if(!isdigit((unsigned char)*s))return false;
        char *end;long n=strtol(s,&end,10);
        if(n<0 || n>4095)return false;
        val.end[i]=n;s=end;
        if(i<3 && *s++!=',')return false;
    }
    while(*s=='\r' || *s=='\n')s++;
    if(*s || val.end[0]==val.end[1] || val.end[2]==val.end[3])return false;
    *c=val;return true;
}
bool travel_frame(travel_cal_t *c,const pod_event_t *a,uint8_t out[8])
{
    if(a->type!=POD_ANALOG || a->length!=16 || (a->flags&3)){c->have_prev=false;return false;}
    float mm[2],dt=(a->time_us>c->prev_us?(a->time_us-c->prev_us):0)*1e-6f;
    const float stroke[2]={130,70};
    for(int i=0;i<2;i++){
        int span=c->end[2*i+1]-c->end[2*i];
        if(!span){c->have_prev=false;return false;}
        mm[i]=(adc_count(a,i)-c->end[2*i])*stroke[i]/span;
        if(mm[i]<0 || mm[i]>stroke[i]){c->have_prev=false;return false;}
    }
    bool valid=c->have_prev && dt>0 && dt<=0.015f;
    for(int i=0;i<2;i++){
        float alpha=dt/(dt+0.02f);
        c->velocity[i]=valid?c->velocity[i]+alpha*((mm[i]-c->prev_mm[i])/dt-c->velocity[i]):0;
        word(out+2*i,lroundf(mm[i]*100));word(out+4+2*i,lroundf(fmaxf(-32768,fminf(32767,c->velocity[i]))));
        c->prev_mm[i]=mm[i];
    }
    c->prev_us=a->time_us;c->have_prev=true;return valid;
}
bool brake_frame(const pod_event_t *a,const motion_output_t *m,uint8_t out[8])
{
    if(!(m->flags&MOTION_VALID) || a->type!=POD_ANALOG || a->length!=16 || (a->flags&12))return false;
    for(int i=0;i<2;i++){
        int count=adc_count(a,i+2);
        // Allow endpoint tolerance before clipping to the CAN pressure range.
        // With the 2:1 input divider and 2.5 V ADC reference, 0.400–4.700 V admits codes 328–3850.
        if(count<328 || count>3850)return false;
        float bar100=(count-409.6f)*(10000.0f/3276.8f);
        word(out+2*i,lroundf(fmaxf(0,fminf(10000,bar100))));
    }
    word(out+4,m->roll);word(out+6,m->pitch);return true;
}
bool mm_frame(const motion_output_t *m,unsigned id,uint8_t out[8])
{
    int axis,accel;
    switch(id){case 0x174:axis=2;accel=4;break;case 0x178:axis=0;accel=3;break;
        case 0x17c:axis=1;accel=5;break;default:return false;}
    float rate=m->axes[axis]*14.0f,force=m->axes[accel]*(0.000976f/0.0001274f);
    memset(out,0,8);
    word(out,lroundf(fmaxf(-32768,fminf(32767,rate)))+32768);
    word(out+4,lroundf(fmaxf(-32768,fminf(32767,force)))+32768);
    return true;
}
static int32_t s32(const uint8_t *p){return (int32_t)(p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24));}
bool nav_frame(const uint8_t p[92],uint8_t out[8])
{
    if(!(p[21]&1) || (p[78]&1) || (p[20]!=3 && p[20]!=4))return false;
    long speed=lround(s32(p+60)*0.36), altitude=lround(s32(p+36)*0.01);
    if(speed<0 || speed>32767 || altitude<-32768 || altitude>32767)return false;
    long heading=lround(s32(p+64)*0.001);
    // The vehicle document specifies signed int16 centidegrees. Use the equivalent
    // signed course [-180,180), avoiding overflow west of 327.67 degrees.
    if(heading < -36000 || heading>36000)return false;
    heading=(heading+54000)%36000-18000;
    word(out,speed);word(out+2,heading);word(out+4,altitude);out[6]=p[23];out[7]=p[20];return true;
}
