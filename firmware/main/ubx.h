#pragma once
#include "log_format.h"
#include <stddef.h>

enum { UBX_PVT_SIZE = 92, UBX_WEEK_MS = 604800000 };
typedef struct {
    uint8_t bytes[UBX_PVT_SIZE + 8];
    size_t count;
    unsigned checksum_errors;
} ubx_reader_t;
typedef void (*ubx_handler_t)(void *ctx, uint8_t cls, uint8_t id, const uint8_t *payload, size_t len);
void ubx_feed(ubx_reader_t *r, uint8_t byte, ubx_handler_t accept, void *ctx);
size_t ubx_configure(uint8_t out[64]);
bool ubx_events(const uint8_t p[UBX_PVT_SIZE], uint64_t now, pod_event_t out[3]);
uint32_t ubx_epoch_delta(uint32_t prev, uint32_t next);
