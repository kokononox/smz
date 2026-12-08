#ifndef AMS_OPTICAL_RETURN_WINDOW_H
#define AMS_OPTICAL_RETURN_WINDOW_H

#include <stdbool.h>
#include <stdint.h>
#include "optical_transient_filter.h"

/* Independent validation primitive only; not wired to Guard or a resume path.
 * The caller locks identity and a generation that changes on ANY calibration
 * edit. It independently classifies against that saved calibration, rejects
 * overlapping/unknown scenes, and accounts for ALL other blockers. This code
 * does not inspect values or confer permission to change/restore calibration.
 * Times are uint32 milliseconds, with all intervals strictly below 2^31 ms. */
typedef struct OpticalReturnWindow {
    uint32_t bank, profile, calibration_generation;
    uint32_t max_age_ms, max_gap_ms, min_duration_ms;
    uint16_t required_samples, count;
    uint32_t started_at, last_at, last_sensor_at[5];
    bool initialized, have_sample, context_changed;
} OpticalReturnWindow;

typedef enum OpticalReturnResult {
    OPTICAL_RETURN_INVALID, OPTICAL_RETURN_WAIT, OPTICAL_RETURN_STABLE,
    OPTICAL_RETURN_CONTEXT_CHANGED
} OpticalReturnResult;

static inline void optical_return_clear_window(OpticalReturnWindow *w) {
    w->count = 0; w->have_sample = false;
}
static inline bool optical_return_init(OpticalReturnWindow *w, uint32_t bank,
    uint32_t profile, uint32_t generation, uint16_t required_samples,
    uint32_t min_duration_ms, uint32_t max_age_ms, uint32_t max_gap_ms) {
    if (!w) return false;
    w->initialized = false; w->context_changed = false;
    optical_return_clear_window(w);
    if (!profile || required_samples < 2u || !min_duration_ms || !max_age_ms ||
        !max_gap_ms || min_duration_ms >= 0x80000000u ||
        max_age_ms >= 0x80000000u || max_gap_ms >= 0x80000000u) return false;
    w->bank=bank; w->profile=profile; w->calibration_generation=generation;
    w->required_samples=required_samples; w->min_duration_ms=min_duration_ms;
    w->max_age_ms=max_age_ms; w->max_gap_ms=max_gap_ms; w->initialized=true;
    return true;
}
/* Each timestamp identifies a real sample, not the poll time. A repeated or
 * partially updated snapshot never counts; invalidity, faults, and excessive
 * gaps reset the window. A bank/profile/generation mismatch latches until the
 * caller explicitly initializes a new pause context. max_age bounds skew too
 * (two individually fresh samples can be up to max_age apart). */
static inline OpticalReturnResult optical_return_observe(OpticalReturnWindow *w,
    uint32_t bank, uint32_t profile, uint32_t generation, uint32_t now,
    const uint32_t sample_at[5], uint8_t valid_mask,
    bool unique_previous, bool sufficient_witnesses, bool other_blocker) {
    if (!w || !w->initialized) return OPTICAL_RETURN_INVALID;
    if (w->context_changed) return OPTICAL_RETURN_CONTEXT_CHANGED;
    if (bank!=w->bank || profile!=w->profile || generation!=w->calibration_generation) {
        optical_return_clear_window(w); w->context_changed=true;
        return OPTICAL_RETURN_CONTEXT_CHANGED;
    }
    if (!sample_at || valid_mask!=OPTICAL_TRANSIENT_ALL_SENSORS ||
        !unique_previous || !sufficient_witnesses || other_blocker) {
        optical_return_clear_window(w); return OPTICAL_RETURN_INVALID;
    }
    for (unsigned i=0;i<5;i++) {
        if ((uint32_t)(now-sample_at[i])>w->max_age_ms) {
            optical_return_clear_window(w); return OPTICAL_RETURN_INVALID;
        }
    }
    if (w->have_sample) {
        uint32_t gap=now-w->last_at;
        if (gap>=0x80000000u) {
            optical_return_clear_window(w); return OPTICAL_RETURN_INVALID;
        }
        if (gap>w->max_gap_ms) optical_return_clear_window(w);
    }
    if (w->have_sample) {
        bool all_new=true;
        for (unsigned i=0;i<5;i++) {
            uint32_t d=sample_at[i]-w->last_sensor_at[i];
            if (d>=0x80000000u) {
                optical_return_clear_window(w); return OPTICAL_RETURN_INVALID;
            }
            if (!d) all_new=false;
        }
        if (!all_new) return OPTICAL_RETURN_WAIT;
    }
    if (!w->have_sample) {
        w->started_at=now; w->count=0; w->have_sample=true;
    }
    for (unsigned i=0;i<5;i++) w->last_sensor_at[i]=sample_at[i];
    w->last_at=now;
    if (w->count<w->required_samples) ++w->count;
    return w->count>=w->required_samples &&
        (uint32_t)(now-w->started_at)>=w->min_duration_ms &&
        (uint32_t)(now-w->started_at)<0x80000000u
        ? OPTICAL_RETURN_STABLE : OPTICAL_RETURN_WAIT;
}
#endif
