#pragma once
#include <sys/types.h>
typedef int esp_err_t;
typedef struct {const char *uri;} httpd_req_t;
enum { ESP_OK=0, ESP_FAIL=-1, HTTPD_404_NOT_FOUND=404 };
int httpd_resp_set_status(httpd_req_t*, const char*);
int httpd_resp_set_type(httpd_req_t*, const char*);
int httpd_resp_set_hdr(httpd_req_t*, const char*, const char*);
int httpd_resp_sendstr(httpd_req_t*, const char*);
int httpd_resp_sendstr_chunk(httpd_req_t*, const char*);
int httpd_resp_send_chunk(httpd_req_t*, const char*, ssize_t);
int httpd_resp_send_err(httpd_req_t*, int, const char*);
