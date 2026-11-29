#pragma once
#include <stdbool.h>
#include "esp_http_server.h"

bool pod_can_read(void);
bool pod_log_visible(unsigned number);
int pod_log_number(const char *name);
esp_err_t pod_list_logs(httpd_req_t *req);
esp_err_t pod_get_log(httpd_req_t *req);
