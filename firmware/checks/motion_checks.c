#include "motion.h"
#include "chassis.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
static const double rad=0.017453292519943295;
static int16_t raw(double value,double scale){long n=lround(value/scale);assert(n>=-32768 && n<=32767);return (int16_t)n;}
static int s16(const uint8_t *p){return (int16_t)(p[0]+256*p[1]);}
static int u16(const uint8_t *p){return p[0]+256*p[1];}
static void put(uint8_t *p,int v){p[0]=v;p[1]=v>>8;}
static void put32(uint8_t *p,int32_t n){uint32_t u=(uint32_t)n;for(int i=0;i<4;i++)p[i]=u>>(8*i);}
static void fixed_tilt(double roll,double pitch)
{
    motion_t s={0};motion_output_t o={0};double r=roll*rad,t=pitch*rad;
    int16_t v[]={5,-7,3,raw(sin(t),.000976),raw(sin(r)*cos(t),.000976),raw(cos(r)*cos(t),.000976)};
    for(int i=0;i<2000;i++)motion_sample(&s,(uint64_t)i*1200,v,true,&(speed_aid_t){0},&o);
    assert(o.flags&MOTION_VALID);assert(fabs(o.roll/100.-roll)<.1 && fabs(o.pitch/100.-pitch)<.1);
}
int main(int argc,char **argv)
{
    assert(argc==1 || argc==2);FILE *trace=argc==2?fopen(argv[1],"w"):NULL;
    assert(argc==1 || trace); if(trace)fputs("time_s,imposed_deg,estimate_deg,accel_tilt_deg,speed_m_s\n",trace);
    fixed_tilt(65,-45);fixed_tilt(-65,45);fixed_tilt(0,0);
    motion_t s={0};motion_output_t o={0};
    unsigned updates=0,accepted=0;double peak=0,steady=0;
    // Upright at rest, roll into right turn, hold 45 deg, exit. The imposed yaw
    // is v*tan(bank)/R in the horizontal plane; rotate world kinematics into body axes.
    for(unsigned i=0;i<25000;i++){
        uint64_t us=(uint64_t)i*1200;double t=us*1e-6;
        double angle=t<4?0:t<7?15*(t-4):t<20?45:t<23?45-15*(t-20):0;
        double rollrate=t>=4 && t<7?15:t>=20 && t<23?-15:0;
        double r=angle*rad,v=t<2?0:t<4?10*(t-2):20;
        double longitudinal=t>=2 && t<4?10:0;
        double yaw=v>0?-9.80665*tan(r)/v:0;
        double fy=v*yaw/9.80665;
        int16_t data[]={raw(rollrate,.07),raw(yaw*sin(r)/rad,.07),raw(yaw*cos(r)/rad,.07),
          raw(longitudinal/9.80665,.000976),raw(fy*cos(r)+sin(r),.000976),raw(-fy*sin(r)+cos(r),.000976)};
        speed_aid_t aid={.valid=true,.speed=v,.longitudinal=longitudinal,.stamp=us-us%40000};
        if(motion_sample(&s,us,data,t<2,&aid,&o)){
            if(trace && updates%10==0 && (o.flags&MOTION_VALID)){
                fprintf(trace,"%.4f,%.4f,%.4f,%.4f,%.4f\n",t,angle,o.roll*.01,atan2(data[4],data[5])/rad,v);
            }
            updates++;if(o.flags&MOTION_VALID){accepted++;double err=fabs(o.roll*.01-angle);
                peak=fmax(peak,err);if(t>=9 && t<=19)steady=fmax(steady,err);}
        }
    }
    if(trace)fclose(trace);
    assert(updates==3000 && accepted>2800 && peak<1 && steady<.2);
    int16_t level[]={0,0,0,0,0,1025};speed_aid_t none={0};
    for(int i=0;i<3000;i++)motion_sample(&s,30000000ULL+(uint64_t)i*1200,level,false,&none,&o);
    assert(!(o.flags&MOTION_VALID));
    for(int i=0;i<200;i++)motion_sample(&s,33600000ULL+(uint64_t)i*1200,level,true,&none,&o);
    assert(!(o.flags&MOTION_VALID));
    for(int i=200;i<600;i++)motion_sample(&s,33600000ULL+(uint64_t)i*1200,level,true,&none,&o);
    assert(o.flags&MOTION_VALID);
    assert(motion_sample(&s,35000000,level,true,&none,&o) && (o.flags&MOTION_GAP) && !(o.flags&MOTION_VALID));
    uint8_t b[8];motion_output_t m={.flags=MOTION_VALID,.axes={10,20,-30,200,-300,1000},.roll=3500,.pitch=-550};
    assert(mm_frame(&m,0x174,b) && u16(b)==32768-420 && u16(b+4)==32768+lround(-300*.000976/.0001274));
    assert(mm_frame(&m,0x178,b) && u16(b)==32768+140);
    assert(mm_frame(&m,0x17c,b) && u16(b)==32768+280);
    m.axes[0]=32000;assert(mm_frame(&m,0x178,b) && u16(b)==65535);
    travel_cal_t c={0};assert(!travel_config(&c,"390,390,0,4095") && !travel_config(&c,"1,2,3,4!"));
    assert(travel_config(&c,"200,3800,3800,200\r\n"));
    pod_event_t a={.type=POD_ANALOG,.length=16,.time_us=5000};
    put(a.data,2000);put(a.data+2,2000);put(a.data+4,2048);put(a.data+6,409);
    assert(!travel_frame(&c,&a,b));a.time_us+=5000;assert(travel_frame(&c,&a,b) && s16(b)==6500 && s16(b+2)==3500);
    assert(brake_frame(&a,&m,b) && s16(b)==5000 && s16(b+2)==0 && s16(b+4)==3500 && s16(b+6)==-550);
    // Both soft endpoints clip to the wire range. A code beyond either fault limit rejects the frame.
    put(a.data+4,328);put(a.data+6,3850);
    assert(brake_frame(&a,&m,b) && s16(b)==0 && s16(b+2)==10000 && s16(b+4)==3500 && s16(b+6)==-550);
    put(a.data+4,327);assert(!brake_frame(&a,&m,b));
    put(a.data+4,2048);put(a.data+6,3851);assert(!brake_frame(&a,&m,b));
    put(a.data+6,409);
    a.flags=4;assert(!brake_frame(&a,&m,b));a.flags=0;put(a.data+4,100);assert(!brake_frame(&a,&m,b));
    a.flags=1;assert(!travel_frame(&c,&a,b));a.flags=0;a.time_us+=5000;assert(!travel_frame(&c,&a,b));
    uint8_t pvt[92]={0};pvt[20]=3;pvt[21]=1;pvt[23]=12;
    put32(pvt+60,13250);put32(pvt+64,35900000);put32(pvt+36,-1500);
    assert(nav_frame(pvt,b) && s16(b)==4770 && s16(b+2)==-100 && s16(b+4)==-15 && b[6]==12 && b[7]==3);
    pvt[21]=0;assert(!nav_frame(pvt,b));
    printf("{\"static_cases\":3,\"virtual_s\":30,\"native_samples\":25000,\"outputs\":%u,\"peak_roll_error_deg\":%.3f,\"steady_45deg_error_deg\":%.3f,\"wire_checks\":true}\n",updates,peak,steady);
}
