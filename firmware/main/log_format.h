#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { POD_PAGE_BYTES = 512, POD_DATA_BYTES = 16, POD_RECORDS = 15 };
enum { POD_ANALOG = 1, POD_CAN = 2, POD_LOST = 3, POD_START = 4, POD_ADC_MISSED = 5, POD_WHEEL = 6,
       POD_GNSS_POSITION = 7, POD_GNSS_MOTION = 8, POD_GNSS_TIME = 9,
       POD_GNSS_PPS = 10, POD_GNSS_STATUS = 11, POD_IMU = 12, POD_IMU_STATUS = 13, POD_CAN_LOCAL = 14, POD_CAN_STATUS = 15, POD_TIRE = 16, POD_TIRE_STATUS = 17, POD_WHEEL_SAMPLE = 18 };
typedef struct {
    uint64_t time_us;
    uint32_t id;
    uint16_t flags;
    uint8_t type;
    uint8_t length;
    uint8_t data[POD_DATA_BYTES];
} pod_event_t;
typedef struct {
    uint64_t session;
    uint32_t seq;
    uint8_t count;
    uint8_t data[POD_PAGE_BYTES];
} pod_page_t;
void pod_page_begin(pod_page_t *p, uint64_t session, uint32_t sequence);
bool pod_page_add(pod_page_t *p, const pod_event_t *event);
void pod_page_seal(pod_page_t *p);
