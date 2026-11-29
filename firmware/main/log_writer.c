#include "log_writer.h"
#include <string.h>
static bool ready(pod_writer_t *w)
{
    if (!w->io.available(w->io.ctx)) w->failed = true;
    return !w->failed;
}
static bool drain(pod_writer_t *w)
{
    if (!ready(w)) return false;
    if (w->bytes && !w->io.write(w->io.ctx, w->batch, w->bytes)) {
        w->failed = true;
        return false;
    }
    w->bytes = 0;
    return true;
}
static bool stage(pod_writer_t *w)
{
    if (!w->page.count) return true;
    pod_page_seal(&w->page);
    memcpy(w->batch + w->bytes, w->page.data, POD_PAGE_BYTES);
    w->bytes += POD_PAGE_BYTES;
    pod_page_begin(&w->page, w->page.session, w->page.seq + 1);
    return w->bytes < sizeof(w->batch) || drain(w);
}
void pod_writer_begin(pod_writer_t *w, pod_io_t io, uint64_t session, uint64_t now)
{
    memset(w, 0, sizeof(*w));
    w->io = io;
    w->last_sync = now;
    pod_page_begin(&w->page, session, 0);
}
bool pod_writer_add(pod_writer_t *w, const pod_event_t *e)
{
    if (!ready(w)) return false;
    if (!pod_page_add(&w->page, e)) { w->failed = true; return false; }
    w->dirty = true;
    return w->page.count < POD_RECORDS || stage(w);
}
bool pod_writer_tick(pod_writer_t *w, uint64_t now, bool finish)
{
    if (!ready(w)) return false;
    if (!w->dirty || (!finish && now - w->last_sync < 250000)) return true;
    if (!stage(w) || !drain(w) || !ready(w)) return false;
    if (!w->io.sync(w->io.ctx)) { w->failed = true; return false; }
    w->last_sync = now;
    w->dirty = false;
    return true;
}
