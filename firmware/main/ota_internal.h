#pragma once
#include "ota.h"
#include "esp_ota_ops.h"
bool pod_ota_allowed(void);
bool pod_ota_authorized(const uint8_t *message, size_t len, const uint8_t tag[32]);
bool pod_ota_request_boot(const esp_partition_t *partition);
bool pod_ota_running_valid(void);
