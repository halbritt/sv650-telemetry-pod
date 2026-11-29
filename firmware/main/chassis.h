#pragma once
#include "log_format.h"
#include "motion.h"
typedef struct {int end[4]; bool have_prev; float prev_mm[2],velocity[2]; uint64_t prev_us;} travel_cal_t;
bool travel_config(travel_cal_t *c,const char *line);
bool travel_frame(travel_cal_t *c,const pod_event_t *adc,uint8_t out[8]);
bool brake_frame(const pod_event_t *adc,const motion_output_t *m,uint8_t out[8]);
bool nav_frame(const uint8_t pvt[92],uint8_t out[8]);
bool mm_frame(const motion_output_t *m,unsigned id,uint8_t out[8]);
