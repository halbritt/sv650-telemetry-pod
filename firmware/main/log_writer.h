#pragma once
#include "log_format.h"
#include <stddef.h>

typedef struct {
    void *ctx;
    bool (*available)(void *ctx);
    bool (*write)(void *ctx, const uint8_t *data, size_t size);
    bool (*sync)(void *ctx);
} pod_io_t;
typedef struct {
    pod_io_t io;
    pod_page_t page;
    uint8_t batch[8 * POD_PAGE_BYTES];
    unsigned bytes;
    uint64_t last_sync;
    bool dirty;
    bool failed;
} pod_writer_t;
void pod_writer_begin(pod_writer_t *w, pod_io_t io, uint64_t session, uint64_t now);
bool pod_writer_add(pod_writer_t *w, const pod_event_t *event);
bool pod_writer_tick(pod_writer_t *w, uint64_t now, bool finish);
