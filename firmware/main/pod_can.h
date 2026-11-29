#pragma once
#include "board.h"
#include "motion.h"
void pod_tx_analog(const pod_event_t *a);
void pod_tx_motion(const motion_output_t *m,uint64_t us);
void pod_tx_navigation(const uint8_t p[92],uint64_t us);
void pod_load_travel_cal(void);
