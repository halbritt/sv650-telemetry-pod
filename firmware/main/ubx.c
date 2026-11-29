#include "ubx.h"
#include <string.h>

static void checksum(const uint8_t *p, size_t n, uint8_t out[2])
{
    uint8_t a = 0, b = 0;
    for (size_t i = 0; i < n; i++) { a += p[i]; b += a; }
    out[0] = a;
    out[1] = b;
}
static void discard(ubx_reader_t *r, size_t n)
{
    r->count -= n;
    memmove(r->bytes, r->bytes + n, r->count);
}
void ubx_feed(ubx_reader_t *r, uint8_t byte, ubx_handler_t accept, void *ctx)
{
    r->bytes[r->count++] = byte;
    while (r->count) {
        const uint8_t *p = r->bytes;
        if (p[0] != 0xb5 || (r->count > 1 && p[1] != 0x62)) { discard(r, 1); continue; }
        if (r->count < 6) return;
        size_t len = p[4] | ((size_t)p[5] << 8);
        if (len > UBX_PVT_SIZE) { discard(r, 1); continue; }
        if (r->count < len + 8) return;
        uint8_t check[2];
        checksum(p + 2, len + 4, check);
        if (memcmp(check, p + 6 + len, 2)) {
            ++r->checksum_errors;
            discard(r, 1);
            continue;
        }
        accept(ctx, p[2], p[3], p + 6, len);
        discard(r, len + 8);
    }
}
static uint32_t u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
}
size_t ubx_configure(uint8_t out[64])
{
    // M9 SPG 4.04 CFG-VALSET version 0, RAM layer. Defaults supply four constellations.
    const uint8_t frame[] = {0xb5,0x62,0x06,0x8a,31,0, 0,1,0,0,
        1,0,0x74,0x10,1,      // UART1OUTPROT-UBX
        2,0,0x74,0x10,0,      // UART1OUTPROT-NMEA
        7,0,0x91,0x20,1,      // MSGOUT-UBX_NAV_PVT_UART1
        1,0,0x21,0x30,40,0,   // RATE-MEAS, milliseconds
        2,0,0x21,0x30,1,0};   // RATE-NAV, one epoch per measurement
    memcpy(out,frame,sizeof(frame));
    checksum(out+2, sizeof(frame)-2, out+sizeof(frame));
    return sizeof(frame)+2;
}
uint32_t ubx_epoch_delta(uint32_t prev, uint32_t next)
{
    return next >= prev ? next - prev : UBX_WEEK_MS - prev + next;
}
bool ubx_events(const uint8_t p[UBX_PVT_SIZE], uint64_t now, pod_event_t out[3])
{
    uint32_t tow = u32(p);
    if (tow >= UBX_WEEK_MS) return false;
    // Low byte preserves fixType, upper bits expose fixOK and invalidLlh independently.
    uint16_t quality = p[20] | ((p[21] & 1) << 8) | ((p[78] & 1) << 9);
    out[0]=(pod_event_t){.type=POD_GNSS_POSITION,.id=tow,.time_us=now,.flags=quality,.length=16};
    memcpy(out[0].data,p+24,8);       // Longitude, latitude (1e-7 degrees).
    memcpy(out[0].data+8,p+36,8);     // Height MSL and horizontal accuracy (mm).
    out[1]=(pod_event_t){.type=POD_GNSS_MOTION,.id=tow,.time_us=now,.flags=quality,.length=16};
    memcpy(out[1].data,p+60,16);      // Ground speed, course, speed and course accuracy.
    out[2]=(pod_event_t){.type=POD_GNSS_TIME,.id=tow,.time_us=now,.flags=p[23],.length=16};
    memcpy(out[2].data,p+4,16);       // Civil time, validity, accuracy, signed ns fraction.
    return true;
}
