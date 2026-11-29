#define _XOPEN_SOURCE 700
#include "sdk.h"
#include "imu.h"
#include "pod_can.h"
#include "pod_can_driver.h"
#include "log_writer.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#include <inttypes.h>

static uint64_t now;
enum {READY,SLEEP,NOTIFY,QUEUE};
typedef struct {ucontext_t cpu;char stack[65536];void(*fn)(void*);uint64_t until;unsigned notifications;int wait;} task_t;
static task_t tasks[2],*current;
static ucontext_t main_ctx;
static int n_tasks;
static uint8_t regs[128];
static unsigned bad_ids,configures,imu_events,valid_angles,status[16][8],local[6],onwire[6],ble[6];
static unsigned gap300,gap301,interrupted,success_after_recovery;
static void (*drdy)(void*);
static unsigned qhead,qcount;
static pod_event_t queue[48];
static unsigned busstate;
static const twai_frame_t *inflight;
static uint8_t before[8];static unsigned borrowed_id;static uint64_t done_at;
static bool lost_callback,noack,stopped;
static FILE *recording;static pod_writer_t writer;
static const unsigned ids[]={0x174,0x178,0x17c,0x300,0x301,0x302};
static int channel(unsigned id){for(int i=0;i<6;i++)if(ids[i]==id)return i;abort();}
static bool measured(void){return now>=4000000 && now<14000000;}
int64_t esp_timer_get_time(void){return now;}
bool pod_wheels_quiet(int64_t unused){(void)unused;return true;}
int gpio_get_level(int pin){return pin==48?!(now>=14700000 && now<14900000):1;}
int gpio_config(const gpio_config_t *p){assert(p->mode==GPIO_MODE_INPUT);assert(p->pin_bit_mask==(1ULL<<48) ||
 (p->pin_bit_mask==(1ULL<<6) && p->intr_type==GPIO_INTR_POSEDGE));return 0;}
int gpio_isr_handler_add(int pin,void(*fn)(void*),void *arg){assert(pin==6 && !arg);drdy=fn;return 0;}
int spi_bus_add_device(int host,const spi_device_interface_config_t*d,spi_device_handle_t *p){
 assert(host==2 && d->command_bits==8 && d->mode==3 && d->spics_io_num==10 && d->clock_speed_hz==1000000);
 *p=regs;return 0;}
int spi_device_polling_transmit(spi_device_handle_t h,spi_transaction_t*t){
 assert(h==regs);unsigned reg=t->cmd&127;unsigned n=t->length/8;assert(n && reg+n<=sizeof(regs));
 if(t->cmd&128){
    if(reg==15 && !bad_ids++){*(uint8_t*)t->rx_buffer=0;return 0;}
    memcpy(t->rx_buffer,regs+reg,n);
    if(reg==0x22){assert(n==12);regs[0x1e]=0;}
 }else{
    assert(n==1);regs[reg]=*(const uint8_t*)t->tx_buffer;
    if(reg==0x12 && regs[reg]==1){memset(regs,0,sizeof(regs));regs[15]=0x6c;}
    if(reg==0x0d){
        assert(regs[0x12]==0x44 && regs[0x11]==0x7c && regs[0x10]==0x76 && regs[0x0b]==128 &&
               regs[0x17]==0x40 && regs[0x15]==5 && regs[0x13]==10 && regs[reg]==2);configures++;
    }
 }
 return 0;
}
static void task_entry(void){current->fn(NULL);abort();}
int xTaskCreate(void(*fn)(void*),const char*n,int sz,void*arg,int prior,TaskHandle_t*out){
 (void)n;(void)sz;(void)prior;assert(!arg && !out && n_tasks<2);task_t*t=&tasks[n_tasks++];t->fn=fn;
 assert(!getcontext(&t->cpu));t->cpu.uc_stack.ss_sp=t->stack;t->cpu.uc_stack.ss_size=sizeof(t->stack);
 t->cpu.uc_link=&main_ctx;makecontext(&t->cpu,task_entry,0);return pdPASS;
}
static void yield(int mode,int ms){current->wait=mode;current->until=now+ms*1000ULL;assert(!swapcontext(&current->cpu,&main_ctx));}
void vTaskDelay(int ms){yield(SLEEP,ms);}
void vTaskDelete(TaskHandle_t t){(void)t;abort();}
TaskHandle_t xTaskGetCurrentTaskHandle(void){return current;}
unsigned ulTaskNotifyTake(int all,int ms){
 assert(all);if(!current->notifications && ms)yield(NOTIFY,ms);
 unsigned n=current->notifications;current->notifications=0;return n;
}
void vTaskNotifyGiveFromISR(TaskHandle_t dst,int*w){task_t*t=dst;++t->notifications;*w=1;}
QueueHandle_t xQueueCreate(unsigned n,unsigned sz){assert(n==48 && sz==sizeof(queue[0]));return queue;}
int xQueueSend(QueueHandle_t q,const void*p,int ms){assert(q==queue && !ms);if(qcount==48)return 0;
 queue[(qhead+qcount++)%48]=*(const pod_event_t*)p;return 1;}
int xQueueReceive(QueueHandle_t q,void*p,int ms){assert(q==queue);if(!qcount)yield(QUEUE,ms);
 if(!qcount)return 0;
 memcpy(p,&queue[qhead],sizeof(queue[0]));qhead=(qhead+1)%48;--qcount;return 1;}
int twai_node_transmit(twai_node_handle_t n,const twai_frame_t*f,int wait){
 (void)n;assert(!inflight && f->header.dlc==8 && f->buffer_len==8 && !wait);
 if(busstate)return ESP_FAIL;
 inflight=f;memcpy(before,f->buffer,8);borrowed_id=f->header.id;done_at=now+250;return 0;}
int twai_node_transmit_wait_all_done(twai_node_handle_t n,int wait){(void)n;assert(!wait);return inflight||busstate?ESP_FAIL:0;}
int twai_node_get_info(twai_node_handle_t n,twai_node_status_t*s,void*u){(void)n;assert(!u);s->state=busstate;return 0;}
int twai_node_recover(twai_node_handle_t n){(void)n;assert(busstate==TWAI_ERROR_BUS_OFF);busstate=0;return 0;}
void pod_rc_can(const pod_event_t *e){if(measured())ble[channel(e->id)]++;}
static bool available(void*x){(void)x;return true;}
static bool append(void*x,const uint8_t *p,size_t n){(void)x;return fwrite(p,1,n,recording)==n;}
static bool syncf(void*x){(void)x;return fflush(recording)==0;}
void pod_queue_event(const pod_event_t *e){
 assert(pod_writer_add(&writer,e) && pod_writer_tick(&writer,now,false));
 if(e->type==POD_IMU){imu_events++;if(e->flags&4)valid_angles++;}
 if(e->type==POD_IMU_STATUS || e->type==POD_CAN_STATUS)status[e->type][e->flags]+=e->id;
 if(e->type==POD_CAN_LOCAL){
    if(measured())local[channel(e->id)]++;
    if(now>=14700000 && now<14900000){if(e->id==0x300)gap300++;if(e->id==0x301)gap301++;}
 }
}
static void put16(uint8_t*p,int n){p[0]=n;p[1]=n>>8;}
int main(int argc,char **argv){
 assert(argc==2);FILE*f=fopen("SUSP.CAL","w");assert(f);fputs("200,3800,3800,200\n",f);fclose(f);
 recording=fopen(argv[1],"wb");assert(recording);pod_writer_begin(&writer,(pod_io_t){.available=available,.write=append,.sync=syncf},4321,0);
 pod_event_t start={.type=POD_START};pod_queue_event(&start);
 assert(pod_tx_init(queue)==0 && pod_imu_start()==0);pod_load_travel_cal();regs[15]=0x6c;
 for(now=0;now<17500000;now+=50){
    if(inflight && now>=done_at){
        assert(inflight->header.id==borrowed_id && !memcmp(inflight->buffer,before,8));
        if(now>=14200000 && !lost_callback){lost_callback=true;inflight=NULL;busstate=TWAI_ERROR_BUS_OFF;}
        else{
            bool ok=!(now>=14400000 && !noack);if(!ok)noack=true;
            if(ok && measured())onwire[channel(borrowed_id)]++;
            if(ok && now>=15000000)success_after_recovery++;
            twai_tx_done_event_data_t ev={.done_tx_frame=inflight,.is_tx_success=ok};
            pod_tx_done(NULL,&ev,NULL);inflight=NULL;
        }
    }
    if(now%1200==0 && regs[0x0d] && drdy){
        if(now>=15500000 && now<15700000)interrupted++;
        else{
            regs[0x1e]=3;memset(regs+0x22,0,12);put16(regs+0x2c,1025);drdy(NULL);
        }
    }
    if(now%5000==0){
        pod_event_t a={.type=POD_ANALOG,.time_us=now,.length=16};
        for(int i=0;i<4;i++)put16(a.data+2*i,2048);
        // Hold an in-tolerance released front brake and full-scale rear brake for alternating seconds.
        if ((now / 1000000) % 2 == 0) {
            put16(a.data+4,393);
            put16(a.data+6,3703);
        }
        pod_tx_analog(&a);
    }
    if(now%40000==0){
        uint8_t p[92]={0};p[20]=3;p[21]=1;p[23]=12;uint32_t tow=now/1000;
        memcpy(p,&tow,4);pod_imu_gnss(p,now);pod_tx_navigation(p,now);
    }
    for(int i=0;i<n_tasks;i++){
        current=&tasks[i];
        if(current->wait==READY || now>=current->until || (current->wait==NOTIFY && current->notifications)||
          (current->wait==QUEUE && qcount)){
            current->wait=READY;assert(!swapcontext(&main_ctx,&current->cpu));
        }
    }
 }
 (void)stopped;
 const unsigned expected[]={1000,1000,1000,2000,1000,250};
 for(int i=0;i<6;i++){
    assert(local[i]==expected[i] && ble[i]==expected[i]);
    assert(abs((int)onwire[i]-(int)expected[i])<=1); // one TX may straddle the interval
 }
 assert(configures>=2 && status[POD_IMU_STATUS][1] && status[POD_IMU_STATUS][3] && interrupted);
 assert(noack && lost_callback && status[POD_CAN_STATUS][2] && status[POD_CAN_STATUS][4]);
 assert(!gap300 && !gap301 && success_after_recovery>100 && valid_angles>1000);
 assert(pod_writer_tick(&writer,now,true));fclose(recording);
 printf("{\"steady_interval_s\":10,\"ids\":[372,376,380,768,769,770],\"local_counts\":[%u,%u,%u,%u,%u,%u],\"driver_completions\":[%u,%u,%u,%u,%u,%u],\"imu_reinitializations\":%u,\"bus_off_recovery\":true,\"sensor_fault_suppression\":true}\n",
 local[0],local[1],local[2],local[3],local[4],local[5],onwire[0],onwire[1],onwire[2],onwire[3],onwire[4],onwire[5],configures-1);
}
