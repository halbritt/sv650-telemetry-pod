#include "board.h"
#include "log_writer.h"
#include "sdk.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <inttypes.h>
#include <setjmp.h>
static int64_t now;
static void (*pps)(void *), (*run)(void *);
static FILE *image;
static pod_writer_t writer;
static jmp_buf finished;
static bool good(void *ctx) { (void)ctx; return true; }
static bool append(void *ctx,const uint8_t *p,size_t n) { (void)ctx; return fwrite(p,1,n,image)==n; }
static bool sync_file(void *ctx) { (void)ctx;return !fflush(image); }
int64_t esp_timer_get_time(void){return now;}
void vTaskDelay(int n){now+=1000*n;}
int uart_driver_install(int port,int rx,int tx,int q,void *events,int flags)
{ assert(port==1 && rx>=1024 && !tx && !q && !events && !flags); return 0; }
int uart_param_config(int port,const uart_config_t *c)
{ assert(port==1 && c->baud_rate==38400 && c->data_bits==8 && !c->parity && c->stop_bits==1 && !c->flow_ctrl);return 0;}
int uart_set_pin(int port,int tx,int rx,int rts,int cts)
{ assert(port==1 && tx==17 && rx==18 && rts==-1 && cts==-1);return 0;}
int gpio_config(const gpio_config_t *c)
{assert(c->pin_bit_mask==(1ULL<<7) && c->mode==GPIO_MODE_INPUT && c->intr_type==GPIO_INTR_POSEDGE);return 0;}
int gpio_isr_handler_add(int pin,void(*fn)(void*),void *ctx)
{assert(pin==7 && !ctx);pps=fn;return 0;}
int xTaskCreate(void(*fn)(void*),const char*name,int stack,void *ctx,int priority,void* result)
{assert(!strcmp(name,"gnss") && stack>=2048 && !ctx && priority>0 && !result);run=fn;return pdPASS;}
int uart_write_bytes(int port,const void *data,size_t n)
{
    assert(port==1);const uint8_t*p=data;
    printf("%" PRId64 " ",now);for(size_t i=0;i<n;i++)printf("%02x",p[i]);puts("");
    return (int)n;
}
int uart_read_bytes(int port,uint8_t *dest,size_t capacity,int timeout)
{
    assert(port==1 && timeout>0 && capacity>=100);
    // Replay file commands are timestamp (us), byte count, optional UART bytes.
    // -1 = PPS, -2 = inject UART error, EOF = return control to the host.
    int n;
    for(;;){
        if(fread(&now,8,1,stdin)!=1)longjmp(finished,1);
        assert(fread(&n,4,1,stdin)==1);
        if(n==-1){pps(NULL);continue;}
        if(n==-2)return -1;
        assert(n>=0 && (size_t)n<=capacity);
        assert(fread(dest,1,n,stdin)==(size_t)n);
        return n;
    }
}
void pod_queue_event(const pod_event_t *e)
{assert(pod_writer_add(&writer,e) && pod_writer_tick(&writer,now,false));}
void pod_queue_isr_event(const pod_event_t *e){pod_queue_event(e);}
int main(int argc,char**argv)
{
    assert(argc==2);image=fopen(argv[1],"wb");assert(image);
    pod_io_t io={.available=good,.write=append,.sync=sync_file};
    pod_writer_begin(&writer,io,1931,0);
    pod_event_t start={.type=POD_START};pod_queue_event(&start);
    assert(pod_gnss_start()==0 && run && pps);
    if(!setjmp(finished))run(NULL);
    assert(pod_writer_tick(&writer,now,true));return fclose(image);
}

void pod_rc_gps(const uint8_t p[92]){(void)p;}

void pod_imu_gnss(const uint8_t p[92],uint64_t us){(void)p;(void)us;}

void pod_tx_navigation(const uint8_t p[92],uint64_t us){(void)p;(void)us;}
