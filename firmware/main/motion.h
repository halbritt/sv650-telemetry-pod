#pragma once
#include <stdbool.h>
#include <stdint.h>
enum { MOTION_ALIGNED=1, MOTION_AIDED=2, MOTION_VALID=4, MOTION_CLIPPED=8, MOTION_GAP=16, MOTION_WIRE_LIMIT=32 };
typedef struct { bool valid; float speed, longitudinal; uint64_t stamp; } speed_aid_t;
typedef struct {
    float up[3], bias[3], bias_sum[3], grav_sum[3], low[6], filtered[6];
    uint64_t last, align_start, aid_at, next_output, agreement_since;
    unsigned calibration_samples;
    bool aligned, had_sample, reacquiring;
    uint16_t interval_flags;
} motion_t;
typedef struct { int16_t axes[6],roll,pitch; uint16_t flags; } motion_output_t;
// Input order is body gyro X,Y,Z followed by specific force X,Y,Z. Pass native counts.
bool motion_sample(motion_t *s,uint64_t us,const int16_t native[6],bool wheels_still,
                   const speed_aid_t *aid,motion_output_t *out);
