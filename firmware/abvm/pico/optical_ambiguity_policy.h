#ifndef AMS_OPTICAL_AMBIGUITY_POLICY_H
#define AMS_OPTICAL_AMBIGUITY_POLICY_H

#include "optical_transient_filter.h"

/* Pure decision helper. It cannot pause a VM, drive a buzzer, validate an
 * operator, change calibration, or write Flash. It is NOT connected to Guard.
 * The caller must lock the original scene/bank across a pause, validate all
 * five fresh, synchronized, calibrated samples, classify independently, and
 * separately process hardware/communication faults. A missing independent BH
 * tolerance is not a valid basis for supplying an outside mask. */
typedef enum OpticalSceneAssessment {
    OPTICAL_SCENE_INVALID,
    OPTICAL_SCENE_PREVIOUS,
    OPTICAL_SCENE_KNOWN_OTHER,
    OPTICAL_SCENE_AMBIGUOUS
} OpticalSceneAssessment;

typedef enum OpticalPolicyDecision {
    OPTICAL_POLICY_INVALID,       /* fault handling remains caller's duty */
    OPTICAL_POLICY_PASS,          /* normal scene handling by caller */
    OPTICAL_POLICY_IGNORE_BRIEF,  /* do not pause/learn for this alone */
    OPTICAL_POLICY_PAUSE_ALARM,
    OPTICAL_POLICY_HOLD_ALARM,
    OPTICAL_POLICY_RESUME_ORIGINAL
} OpticalPolicyDecision;

typedef struct OpticalAmbiguityPolicy {
    OpticalTransientFilter transient;
    bool paused;
} OpticalAmbiguityPolicy;

static inline void optical_ambiguity_reset(OpticalAmbiguityPolicy *p) {
    if (!p) return;
    optical_transient_reset(&p->transient);
    p->paused = false;
}

/* stable_previous is asserted only after the caller independently validates
 * stable return to the original scene (including its intended sample and
 * corroboration requirements); other_blocker includes every non-optical fault.
 * sample_at is the snapshot time, not time of polling. A recognized scene is
 * never delayed by the transient filter. A paused policy never auto-resumes to
 * another scene or on invalid/uncertain data. This helper never grants repair. */
static inline OpticalPolicyDecision optical_ambiguity_observe(
    OpticalAmbiguityPolicy *p, OpticalSceneAssessment scene,
    uint8_t valid_mask, uint8_t outside_mask, uint32_t sample_at,
    uint32_t max_gap_ms, bool stable_previous, bool other_blocker) {
    if (!p) return OPTICAL_POLICY_INVALID;
    if (scene < OPTICAL_SCENE_INVALID || scene > OPTICAL_SCENE_AMBIGUOUS ||
        scene == OPTICAL_SCENE_INVALID ||
        valid_mask != OPTICAL_TRANSIENT_ALL_SENSORS ||
        (outside_mask & (uint8_t)~OPTICAL_TRANSIENT_ALL_SENSORS) ||
        !max_gap_ms || (scene == OPTICAL_SCENE_PREVIOUS && outside_mask)) {
        optical_transient_reset(&p->transient);
        return p->paused ? OPTICAL_POLICY_HOLD_ALARM : OPTICAL_POLICY_INVALID;
    }
    if (p->paused) {
        optical_transient_reset(&p->transient);
        if (scene == OPTICAL_SCENE_PREVIOUS && stable_previous && !other_blocker) {
            p->paused = false;
            return OPTICAL_POLICY_RESUME_ORIGINAL;
        }
        return OPTICAL_POLICY_HOLD_ALARM;
    }
    if (scene != OPTICAL_SCENE_AMBIGUOUS) {
        optical_transient_reset(&p->transient);
        return OPTICAL_POLICY_PASS;
    }
    /* An ambiguous zero-mask case is not a one-sensor transient. */
    if (!outside_mask) {
        optical_transient_reset(&p->transient);
        p->paused = true;
        return OPTICAL_POLICY_PAUSE_ALARM;
    }
    OpticalTransientResult r = optical_transient_observe(
        &p->transient, valid_mask, outside_mask, sample_at, max_gap_ms);
    if (r == OPTICAL_TRANSIENT_PENDING) return OPTICAL_POLICY_IGNORE_BRIEF;
    if (r == OPTICAL_TRANSIENT_PERSISTENT || r == OPTICAL_TRANSIENT_MULTIPLE) {
        p->paused = true;
        return OPTICAL_POLICY_PAUSE_ALARM;
    }
    return OPTICAL_POLICY_INVALID;
}
#endif
