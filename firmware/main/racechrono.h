#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
typedef struct {uint32_t hour; uint8_t sync; bool have_hour;} rc_clock_t;
bool rc_gps(const uint8_t pvt[92],rc_clock_t *clock,uint8_t main[20],uint8_t time[3]);
typedef struct {uint32_t id; uint64_t last; uint16_t ms; bool used,sent;} rc_rule_t;
typedef struct {rc_rule_t rules[64]; bool all; uint16_t ms;} rc_filter_t;
bool rc_configure(rc_filter_t *f,const uint8_t *data,size_t n);
rc_rule_t *rc_due(rc_filter_t *f,uint32_t id,uint64_t us);
size_t rc_can(uint32_t id,const uint8_t *data,size_t n,uint8_t out[20]);
