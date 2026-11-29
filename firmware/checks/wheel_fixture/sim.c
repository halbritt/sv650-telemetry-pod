#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include "wheels.c"

static uint64_t now,origin;
static int step,fail_step,wrong_config,not_ready,registered;
static uint8_t config;
static int16_t codes[2]={1340,1320};
static jmp_buf complete;
static unsigned sample_rows;
static unsigned freq[2], edges[2];
static uint64_t next_monitor;
static FILE *output;
static pod_page_t page;
static uint32_t seq;
static bool simulating;
int64_t esp_timer_get_time(void){return now;}
uint32_t xTaskGetTickCount(void){return now/1000;}

int i2c_new_master_bus(const i2c_master_bus_config_t *c,void **b){
    assert(c->sda_io_num==14 && c->scl_io_num==21);*b=&registered;return 0;
}
int i2c_master_bus_add_device(void*b,const i2c_device_config_t*c,void**d){
    assert(b && c->device_address==0x44 && c->scl_speed_hz==100000);*d=b;return 0;
}
int xTaskCreate(void(*task)(void*),const char*n,int stack,void*a,int p,void*h){
    (void)n;(void)stack;(void)a;(void)p;(void)h;
    assert(task==monitor_task || task==sample_task);registered++;return pdPASS;
}
int i2c_master_transmit(void*d,const uint8_t*c,size_t len,int t){
    assert(d && t==8);
    if (++step==fail_step) return -1;
    if(step==2){assert(len==2 && c[0]==0x40 && (c[1]==0x78||c[1]==0x98));config=c[1];}
    else {assert(step==3 && len==1 && c[0]==0x08);}
    return 0;
}
int i2c_master_transmit_receive(void*d,const uint8_t*c,size_t n,uint8_t*out,size_t len,int t){
    assert(d && t==8 && n==1);
    if (++step==fail_step) return -1;
    switch(step){
      case 1:assert(len==2 && *c==0x10);memset(out,0,len);break;
      case 4:assert(len==1 && *c==0x24);*out=not_ready?0:128;break;
      case 5:assert(len==1 && *c==0x20);*out=wrong_config?0:config;break;
      case 6:{assert(len==2 && *c==0x10);uint16_t v=(uint16_t)codes[config==0x98];
              out[0]=v>>8;out[1]=v;break;}
      default:abort();
    }
    return 0;
}
void vTaskDelay(uint32_t ticks){assert(ticks==5);now+=5000;}
static void flush(void){
    pod_page_seal(&page);assert(fwrite(page.data,1,512,output)==512);
    pod_page_begin(&page,42,++seq);
}
static void write_record(pod_event_t event){
    if(!pod_page_add(&page,&event)){flush();assert(pod_page_add(&page,&event));}
}
void pod_queue_event(const pod_event_t *e){
    assert(simulating && e->type==18 && e->id==sample_rows%2);
    uint32_t count;memcpy(&count,e->data,4);assert(count==edges[e->id]);
    if(sample_rows>=4) assert(e->flags==7);
    sample_rows++;write_record(*e);
}
void xTaskDelayUntil(uint32_t *last,uint32_t ticks){
    assert(ticks==10);
    if(sample_rows>=400) longjmp(complete,1);
    uint64_t target=(uint64_t)(*last+ticks)*1000;
    for(;;){
        uint64_t front=origin+((uint64_t)(edges[0]+1)*1000000)/freq[0];
        uint64_t rear=origin+((uint64_t)(edges[1]+1)*1000000)/freq[1];
        unsigned idx=front<=rear?0:1;uint64_t t=idx==0?front:rear;
        if(next_monitor<=t && next_monitor<=target){
            now=next_monitor;next_monitor+=20000;
            for(unsigned k=0;k<2;k++) wheel_supply_at(&wheels[k],now,true,codes[k]);
        } else if(t<=target){
            now=t;pod_wheel_activity(idx);edges[idx]++;
        } else break;
    }
    now=target;*last+=ticks;
}
static void run_faults(void){
    int16_t val;
    for(unsigned index=0;index<2;index++){
        step=0;assert(read_supply(index,&val) && val==codes[index]);
        for(fail_step=1;fail_step<=6;fail_step++){step=0;assert(!read_supply(index,&val));}
        fail_step=0;not_ready=1;step=0;assert(!read_supply(index,&val));not_ready=0;
        wrong_config=1;step=0;assert(!read_supply(index,&val));wrong_config=0;
    }
    wheel_capture_t w={0};
    #define FLAGS(t) (wheel_sample(&w,0,(t)).flags)
    wheel_supply_at(&w,1,true,1340);wheel_edge_at(&w,2);wheel_edge_at(&w,1002);
    assert(FLAGS(1002)==7 && FLAGS(3003)==3);
    wheel_edge_at(&w,4002);assert(FLAGS(4002)==3);wheel_edge_at(&w,5002);assert(FLAGS(5002)==7);
    assert(FLAGS(100002)==0);wheel_supply_at(&w,100002,true,1340);assert(FLAGS(100002)==3);
    for(int code=-100;code<=3000;code+=3100){
        wheel_supply_at(&w,105000,true,code);assert(FLAGS(105000)==1);
        wheel_supply_at(&w,106000,true,1340);wheel_edge_at(&w,106100);assert(FLAGS(106100)==3);
        wheel_edge_at(&w,107100);assert(FLAGS(107100)==7);
        memset(&w,0,sizeof(w));
    }
    wheel_supply_at(&w,300000,false,0);assert(FLAGS(300000)==0);
    // Sub-hertz capture with regular rail checks, and a full restart after silence.
    for(int i=0;i<=450;i++){
        uint64_t t=7000000ULL+i*10000;wheel_supply_at(&w,t,true,1340);
        if(i==1||i==151||i==401||i==450)wheel_edge_at(&w,t);
        if(i==151||i==450)assert(FLAGS(t)==7);
        if(i==401)assert(FLAGS(t)==3);
    }
}
int main(int argc,char**argv){
    assert(argc==4);freq[0]=atoi(argv[2]);freq[1]=atoi(argv[3]);
    assert(pod_wheel_tasks_start()==0 && registered==2);run_faults();
    output=fopen(argv[1],"wb");assert(output);pod_page_begin(&page,42,0);
    // Timestamp range straddles the 32-bit-microsecond rollover.
    now=origin=4294500000ULL;next_monitor=now;pod_wheels_init_clock();
    assert(!pod_wheels_quiet(30000000));write_record((pod_event_t){.type=4,.time_us=now});
    simulating=true;if(!setjmp(complete)) sample_task(NULL);
    assert(edges[0]==freq[0]*199/100 && edges[1]==freq[1]*199/100);
    assert(!pod_wheels_quiet(30000000));now+=30000001;assert(pod_wheels_quiet(30000000));
    flush();assert(fclose(output)==0);
    printf("front_edges=%u rear_edges=%u records=%u\n",edges[0],edges[1],sample_rows);
}
