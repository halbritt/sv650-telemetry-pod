#pragma once
#include <stdbool.h>
#include "esp_err.h"

void pod_wheels_init_clock(void);
void pod_wheel_activity(unsigned index);
#include <stdint.h>
bool pod_wheels_quiet(int64_t us);
bool pod_parked(void);
bool pod_media_ok(void);
bool pod_log_visible(unsigned number);
bool pod_snapshot_requested(void);
esp_err_t pod_download_init(void);
int pod_log_number(const char *name);
