#include "wheel_capture.h"
#include <string.h>

enum { RAIL_TIMEOUT_US = 100000, MAX_PERIOD_US = 2000000 };

void wheel_edge_at(wheel_capture_t *wheel, uint64_t now)
{
    uint64_t elapsed = now - wheel->last_edge_us;
    bool consecutive = wheel->seen && elapsed <= MAX_PERIOD_US &&
                       (!wheel->period_us || elapsed <= 2ULL * wheel->period_us);
    wheel->period_us = consecutive ? (uint32_t)elapsed : 0;
    wheel->count++;
    wheel->seen = true;
    wheel->last_edge_us = now;
}

void wheel_supply_at(wheel_capture_t *wheel, uint64_t now, bool measured, int16_t code)
{
    // 4.703125 mV/code with the fitted 301:1 dividers and gain of four.
    // 5.4--7.2 V screens gross faults on a nominal 6.3 V switched output.
    bool good = measured && code >= 1149 && code <= 1530;
    if (!wheel->healthy || !good || now - wheel->rail_us > RAIL_TIMEOUT_US)
        wheel->valid_since_us = now;
    wheel->healthy = good;
    wheel->measured = measured;
    wheel->rail_code = measured ? code : 0;
    wheel->rail_us = now;
}

pod_event_t wheel_sample(const wheel_capture_t *wheel, unsigned index, uint64_t now)
{
    uint64_t age = now - wheel->last_edge_us;
    uint64_t rail_age = now - wheel->rail_us;
    uint32_t period = wheel->period_us;
    uint32_t age32 = wheel->seen && age < UINT32_MAX ? (uint32_t)age : UINT32_MAX;
    uint16_t rail_ms = wheel->measured && rail_age / 1000 < UINT16_MAX ?
                       (uint16_t)(rail_age / 1000) : UINT16_MAX;
    bool fresh = wheel->measured && rail_age <= RAIL_TIMEOUT_US;
    bool good = fresh && wheel->healthy;
    // Expire two missed teeth after the previous edge, capped at two seconds.
    bool timed = good && period && wheel->last_edge_us - period > wheel->valid_since_us &&
                 age <= 2ULL * period && age <= MAX_PERIOD_US;
    pod_event_t event = {.type=POD_WHEEL_SAMPLE, .id=index, .time_us=now, .length=16,
                         .flags=(fresh ? 1 : 0) | (good ? 2 : 0) | (timed ? 4 : 0)};
    // ESP32-S3 and the on-disk record both use little endian.
    memcpy(event.data, &wheel->count, 4);
    memcpy(event.data+4, &period, 4);
    memcpy(event.data+8, &age32, 4);
    memcpy(event.data+12, &wheel->rail_code, 2);
    memcpy(event.data+14, &rail_ms, 2);
    return event;
}
