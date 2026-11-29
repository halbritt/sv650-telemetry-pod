#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

esp_err_t pod_ota_init(void);
int pod_ota_register(void);
void pod_ota_link_reset(void);
void pod_ota_poll(void);
void pod_ota_radio_ready(bool ready);
void pod_ota_recorder_ready(bool ready);
bool pod_ota_apply_pending(void);
void pod_ota_apply_closed(void);
