#pragma once
#include "log_format.h"

typedef struct {
    uint64_t last_edge_us;
    uint64_t rail_us;
    uint64_t valid_since_us;
    uint32_t count;
    uint32_t period_us;
    int16_t rail_code;
    bool seen, measured, healthy;
} wheel_capture_t;

void wheel_edge_at(wheel_capture_t *wheel, uint64_t now);
void wheel_supply_at(wheel_capture_t *wheel, uint64_t now, bool measured, int16_t code);
pod_event_t wheel_sample(const wheel_capture_t *wheel, unsigned index, uint64_t now);
