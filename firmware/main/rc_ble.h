#pragma once
#include "board.h"
esp_err_t pod_rc_start(void);
void pod_rc_gps(const uint8_t payload[92]);
void pod_rc_can(const pod_event_t *event);
void pod_rc_can_isr(const pod_event_t *event,BaseType_t *wake);
