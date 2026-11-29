#include "download_http.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
static bool allowed, interrupt, ended;
static int status;
static char body[8192];
static size_t size;
bool pod_can_read(void) { return allowed; }
bool pod_log_visible(unsigned n) { return n<2; }
int httpd_resp_set_status(httpd_req_t*r,const char*s) {(void)r;status=atoi(s);return 0;}
int httpd_resp_set_type(httpd_req_t*r,const char*s) {(void)r;(void)s;return 0;}
int httpd_resp_set_hdr(httpd_req_t*r,const char*k,const char*v) {(void)r;(void)k;(void)v;return 0;}
int httpd_resp_send_chunk(httpd_req_t*r,const char*b,ssize_t n) {
    (void)r;
    if(!n){ended=true;return 0;}
    assert(n>0 && size+n<sizeof(body));memcpy(body+size,b,n);size+=n;body[size]=0;
    if(interrupt)allowed=false;
    return 0;
}
int httpd_resp_sendstr_chunk(httpd_req_t*r,const char*s){return httpd_resp_send_chunk(r,s,s?strlen(s):0);}
int httpd_resp_sendstr(httpd_req_t*r,const char*s){return httpd_resp_sendstr_chunk(r,s);}
int httpd_resp_send_err(httpd_req_t*r,int code,const char*s){status=code;return httpd_resp_sendstr(r,s);}
static void reset(void){status=200;size=0;body[0]=0;allowed=true;ended=interrupt=false;}
int main(void){
    assert(mkdir("sd",0700)==0);
    char data[5100];for(unsigned i=0;i<sizeof(data);++i)data[i]=i%251;
    const char *files[]={"sd/L0000001.BIN","sd/L0000002.BIN","sd/SECRET.TXT"};
    for(unsigned i=0;i<3;++i){FILE*f=fopen(files[i],"wb");assert(f && fwrite(data,1,sizeof(data),f)==sizeof(data));assert(!fclose(f));}
    httpd_req_t r={.uri="/"};reset();assert(!pod_list_logs(&r) && ended && strstr(body,"L0000001.BIN") && !strstr(body,"0000002") && !strstr(body,"SECRET"));
    reset();r.uri="/logs/L0000001.BIN";assert(!pod_get_log(&r) && ended && size==sizeof(data) && !memcmp(data,body,size));
    reset();interrupt=true;assert(pod_get_log(&r)==ESP_FAIL && !ended && size==2048 && !memcmp(data,body,size));
    reset();allowed=false;assert(!pod_get_log(&r) && status==503);
    reset();allowed=false;assert(!pod_list_logs(&r) && status==503);
    const char *hidden[]={"/logs/L0000002.BIN","/logs/L0000000.BIN","/logs/../SECRET.TXT","/logs/L0000001.BIN?action=delete"};
    for(unsigned i=0;i<4;i++){reset();r.uri=hidden[i];assert(!pod_get_log(&r) && status==404);}
    puts("Index, complete binary transfer, interrupted transfer, unavailable media, active file, missing file and malformed paths passed");
}
