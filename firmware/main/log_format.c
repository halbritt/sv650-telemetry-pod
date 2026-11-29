#include "log_format.h"
#include <string.h>

static void le(uint8_t *dst, uint64_t val, unsigned bytes)
{
    for (unsigned i = 0; i < bytes; i++) {
        dst[i] = (uint8_t)val;
        val >>= 8;
    }
}
static uint32_t crc32(const uint8_t *data, unsigned size)
{
    // Reflected IEEE CRC-32, four bits per step.
    static const uint32_t table[16] = {
        0,0x1db71064,0x3b6e20c8,0x26d930ac,0x76dc4190,0x6b6b51f4,0x4db26158,0x5005713c,
        0xedb88320,0xf00f9344,0xd6d6a3e8,0xcb61b38c,0x9b64c2b0,0x86d3d2d4,0xa00ae278,0xbdbdf21c
    };
    uint32_t crc = UINT32_MAX;
    for (unsigned i = 0; i < size; ++i) {
        crc ^= data[i];
        crc = (crc >> 4) ^ table[crc & 15];
        crc = (crc >> 4) ^ table[crc & 15];
    }
    return ~crc;
}
void pod_page_begin(pod_page_t *p, uint64_t session, uint32_t sequence)
{
    memset(p, 0, sizeof(*p));
    p->session = session;
    p->seq = sequence;
    memcpy(p->data, "SVLG", 4);
    p->data[4] = 1;
    le(p->data + 8, session, 8);
    le(p->data + 16, sequence, 4);
}
bool pod_page_add(pod_page_t *p, const pod_event_t *e)
{
    if (p->count == POD_RECORDS || e->length > POD_DATA_BYTES) return false;
    uint8_t *dst = p->data + 24 + p->count * 32;
    le(dst, e->time_us, 8);
    dst[8] = e->type;
    dst[9] = e->length;
    le(dst + 10, e->flags, 2);
    le(dst + 12, e->id, 4);
    memcpy(dst + 16, e->data, e->length);
    ++p->count;
    return true;
}
void pod_page_seal(pod_page_t *p)
{
    p->data[5] = p->count;
    le(p->data + 508, crc32(p->data, 508), 4);
}
