#ifndef AMS_OPTICAL_TRANSIENT_FILTER_H
#define AMS_OPTICAL_TRANSIENT_FILTER_H

#include <stdbool.h>
#include <stdint.h>

/* Primitive only: it does not classify a scene, pause, resume or calibrate.
 * Callers must supply five valid, synchronized, calibrated readings compared
 * against the current scene, and must handle connection faults separately. */
#define OPTICAL_TRANSIENT_ALL_SENSORS 0x1fu
#define OPTICAL_TRANSIENT_DELAY_MS 3000u

typedef enum OpticalTransientResult {
    OPTICAL_TRANSIENT_INVALID,
    OPTICAL_TRANSIENT_NORMAL,
    OPTICAL_TRANSIENT_MULTIPLE,
    OPTICAL_TRANSIENT_PENDING,
    OPTICAL_TRANSIENT_PERSISTENT
} OpticalTransientResult;

typedef struct OpticalTransientFilter {
    bool active;
    uint8_t sensor_mask;
    uint32_t started_at;
    uint32_t last_sample_at;
} OpticalTransientFilter;

static inline void optical_transient_reset(OpticalTransientFilter *filter) {
    if (filter) {
        filter->active = false;
        filter->sensor_mask = 0u;
        filter->started_at = 0u;
        filter->last_sample_at = 0u;
    }
}

/* now is the synchronized snapshot time (uint32_t milliseconds). Repeating a
 * snapshot never advances its clock. max_gap_ms limits how long a missing or
 * unobserved sample can be counted as continuous; callers must invoke with
 * valid_mask != ALL when data becomes stale. Bits outside the five channels,
 * uncalibrated/invalid data and max_gap_ms==0 are rejected, not ignored. */
static inline OpticalTransientResult optical_transient_observe(
    OpticalTransientFilter *filter, uint8_t valid_mask, uint8_t outside_mask,
    uint32_t now, uint32_t max_gap_ms) {
    const uint8_t all = OPTICAL_TRANSIENT_ALL_SENSORS;
    if (!filter) return OPTICAL_TRANSIENT_INVALID;
    if (valid_mask != all || (outside_mask & (uint8_t)~all) || !max_gap_ms) {
        optical_transient_reset(filter);
        return OPTICAL_TRANSIENT_INVALID;
    }
    if (!outside_mask) {
        optical_transient_reset(filter);
        return OPTICAL_TRANSIENT_NORMAL;
    }
    if ((outside_mask & (uint8_t)(outside_mask - 1u)) != 0u) {
        optical_transient_reset(filter);
        return OPTICAL_TRANSIENT_MULTIPLE;
    }
    if (!filter->active || filter->sensor_mask != outside_mask ||
        (uint32_t)(now - filter->last_sample_at) > max_gap_ms) {
        filter->active = true;
        filter->sensor_mask = outside_mask;
        filter->started_at = now;
        filter->last_sample_at = now;
        return OPTICAL_TRANSIENT_PENDING;
    }
    filter->last_sample_at = now;
    return (uint32_t)(now - filter->started_at) >= OPTICAL_TRANSIENT_DELAY_MS
        ? OPTICAL_TRANSIENT_PERSISTENT : OPTICAL_TRANSIENT_PENDING;
}
#endif
