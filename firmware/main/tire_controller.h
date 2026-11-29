#pragma once
#include "log_format.h"
#include <stddef.h>

typedef struct {
    bool (*exchange)(const uint8_t *tx, uint8_t *rx, size_t count);
    void (*delay_us)(unsigned us);
    uint64_t (*now_us)(void);
} tire_bus_t;
typedef enum {
    TIRE_EMPTY, TIRE_FRAME, TIRE_INVALID, TIRE_IO, TIRE_ECC, TIRE_OVERFLOW,
    TIRE_CLOCK, TIRE_CONFIGURATION, TIRE_MISSING, TIRE_BUS_ERROR
} tire_result_t;
bool tire_configure(const tire_bus_t *bus);
tire_result_t tire_next(const tire_bus_t *bus, pod_event_t *out);
unsigned tire_missing_groups(const uint64_t last[8],uint64_t now);
