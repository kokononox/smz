#include "guard_runtime.h"
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
#include "calibration_store.h"
#include "calibration_runtime.h"
#endif

#include <string.h>
#include "light_sensor.h"
#include "photocell_sensor.h"
#include "alpha_independent_sensor.h"
#include "alpha_joint_probe.h"

#define GUARD_VERSION_V1 1u
#define GUARD_VERSION_V2 2u
#define GUARD_VERSION_V3 3u
#define GUARD_VERSION_V4 4u
#define GUARD_VERSION_V5 5u
#define GUARD_VERSION_V6 6u
#define GUARD_VERSION_V7 7u
#define GUARD_VERSION_V8 8u
#define GUARD_PROFILE_COUNT 9u
#define GUARD_PROFILE_SIZE_V1 20u
#define GUARD_PROFILE_SIZE_V2 24u
#define GUARD_PROFILE_SIZE_V4 76u
#define GUARD_PROFILE_SIZE_V6 92u
#define GUARD_PROFILE_SIZE_V8 96u
#define GUARD_PHOTOCELL_ADC_MAX 4095u
#ifndef ABVM_ALPHA_MODE
#define ABVM_ALPHA_MODE 0
#endif
#define GUARD_BUZZER_CUE_COUNT 23u
#define GUARD_BUZZER_CUE_SIZE 52u
#define GUARD_PAIR_MAX_AGE_SKEW_MS 250u
/* Provisional debounce: validate on the actual board and scenes. */
#ifndef ABVM_ALPHA_JOINT_EXPERIMENT
#define ABVM_ALPHA_JOINT_EXPERIMENT 0
#endif
/* Host-only experiment: never enable this in a device build. */
#ifndef ABVM_ALPHA_START_PREFLIGHT_LAB
#define ABVM_ALPHA_START_PREFLIGHT_LAB 0
#endif
#if ABVM_ALPHA_START_PREFLIGHT_LAB && (!defined(ABVM_HOST_ONLY_TEST) || !ABVM_HOST_ONLY_TEST)
#error "Alpha start preflight lab is restricted to host tests"
#endif
#if ABVM_ALPHA_START_PREFLIGHT_LAB && (!ABVM_ALPHA_MODE || !ABVM_ALPHA_JOINT_EXPERIMENT)
#error "Alpha start preflight lab requires experimental Alpha joint mode"
#endif
#define GUARD_ALPHA_UNCERTAIN_MS 1000u
#define GUARD_ALPHA_INTERLOCK_MAX_AGE_MS 250u
#define GUARD_RATIO_SCALE 32768u
#define GUARD_ROUTE_DC 5u
#define GUARD_ROUTE_RESTART 2u
#define GUARD_ROUTE_STARTUP 3u
#define GUARD_ROUTE_WHISPER 10u
#define GUARD_ROUTE_WHISPER_REPEAT 12u
#define GUARD_ROUTE_TARGETED_REPEAT 14u
#define GUARD_ROUTE_GAME 8u

typedef struct GuardProfile {
    uint8_t id;
    uint8_t calibration_cue;
    uint16_t route_id;
    uint32_t low;
    uint32_t high;
    uint32_t stable_ms;
    uint32_t hysteresis;
    uint32_t cooldown_ms;
    uint32_t next_allowed;
    uint32_t mean_center_half_tenths;
    uint32_t mean_tolerance_half_tenths;
    int32_t difference_center_tenths;
    uint32_t difference_tolerance_tenths;
    bool dual_calibrated;
    AlphaAxisProfile independent_primary;
    AlphaAxisProfile independent_secondary;
    uint16_t photocell_center;
    uint16_t photocell_tolerance;
    uint16_t photocell_low;
    uint16_t photocell_high;
    bool photocell_calibrated;
    uint16_t photocell2_center;
    uint16_t photocell2_tolerance;
    uint16_t photocell2_low;
    uint16_t photocell2_high;
    bool photocell2_calibrated;
    uint8_t custom_count,custom_volume,custom_envelope;
    uint16_t custom_hz[8],custom_duration_ms[8],custom_gap_ms[8];
} GuardProfile;
typedef struct GuardBuzzerCue {
    uint8_t count,volume,envelope;
    uint16_t hz[8],duration_ms[8],gap_ms[8];
} GuardBuzzerCue;

typedef struct GuardState {
    bool available;
    bool running;
    bool paused;
    bool dual_sensor;
    bool photocell_experiment;
    uint8_t sample_mode;
    uint8_t active;
    uint8_t candidate;
    uint8_t last_stable;
    uint8_t stage;
    bool targeted_active;
    bool dc_then_login_pending;
    bool whisper_light_active;
    uint16_t whisper_light_route;
    bool input_locked;
    bool whisper_pending;
    bool whisper_pending_replaces_targeted;
    uint8_t whisper_pending_profile;
    uint16_t whisper_pending_route;
    uint32_t whisper_pending_lux;
    bool whisper_followup_pending;
    uint32_t whisper_followup_lux;
    uint32_t sensor_timeout_ms;
    uint32_t candidate_since;
    uint32_t last_good_sample_at;
    uint32_t watchdog_timeout_ms;
    uint32_t stage_started_at;
    uint32_t watchdog_deadline;
    bool watchdog_enabled;
    bool watchdog_tripped;
    bool manual_game_catchup;
    bool whisper_was_active;
    bool alpha_uncertain_timing;
    uint8_t alpha_uncertain_kind;
    uint32_t alpha_uncertain_since;
    bool last_pair_valid;
    uint32_t last_lux1_tenths;
    uint32_t last_lux2_tenths;
    int32_t last_difference_tenths;
    GuardProfile profiles[GUARD_PROFILE_COUNT];
    GuardBuzzerCue buzzer_cues[GUARD_BUZZER_CUE_COUNT];
    GuardRuntimeEvent pending;
    bool event_pending;
#if defined(ABVM_ALPHA_RECAL_INTERLOCK_LAB) && ABVM_ALPHA_RECAL_INTERLOCK_LAB
    uint16_t lab_recal_required;
    bool lab_anchor_stop_pending;
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
    bool lab_recal_write_attempted;
    uint32_t lab_recal_last_write_at;
#endif
#endif
} GuardState;

static GuardState guard;

static uint16_t independent_axis_mask(bool secondary,uint32_t lux_tenths);
static bool inside_alpha_dual(const GuardProfile *profile,
                              uint32_t lux1_tenths,uint32_t lux2_tenths,
                              bool widened);

static uint16_t read_u16_le(const uint8_t *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
static uint32_t read_u32_le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static int32_t read_i32_le(const uint8_t *p) {
    return (int32_t)read_u32_le(p);
}
static bool reached(uint32_t now, uint32_t due) {
    return (int32_t)(now - due) >= 0;
}
static void emit(uint8_t type,uint8_t profile_id,uint16_t route_id,
                 uint8_t context,uint32_t lux,const char *reason);
static uint8_t expected_profile(void) {
    return guard.watchdog_enabled&&guard.stage>=1u&&guard.stage<5u?
        (uint8_t)(guard.stage+1u):0u;
}
static void trip_operator_watchdog(AbvmVm *vm,uint32_t now,
                                   uint8_t expected,const char *reason) {
    guard.paused=true;
    guard.watchdog_tripped=true;
    if(vm->status==ABVM_STATUS_RUNNING)(void)abvm_pause(vm,now);
    emit(GUARD_EVENT_WATCHDOG_TRIPPED,expected,0u,0u,0u,reason);
}
static void watchdog_advance(uint32_t now) {
    if(!guard.watchdog_enabled)return;
    if(guard.stage>=5u) {
        guard.watchdog_enabled=false;
        guard.watchdog_deadline=0u;
        return;
    }
    guard.stage_started_at=now;
    guard.watchdog_deadline=now+guard.watchdog_timeout_ms;
}
static GuardProfile *profile_by_id(uint8_t id);
static void arm_light_whisper_cooldown(uint8_t profile_id,uint32_t now) {
    GuardProfile *profile=profile_by_id(profile_id);
    if(profile&&profile->cooldown_ms)
        profile->next_allowed=now+profile->cooldown_ms;
}
static GuardProfile *profile_by_id(uint8_t id) {
    for (uint8_t i = 0; i < GUARD_PROFILE_COUNT; ++i)
        if (guard.profiles[i].id == id) return &guard.profiles[i];
    return NULL;
}
static uint16_t independent_axis_mask(bool secondary,uint32_t lux_tenths) {
    AlphaAxisProfile axis[ALPHA_PROFILE_COUNT]={{0}};
    for(uint8_t id=1u;id<=ALPHA_PROFILE_COUNT;++id) {
        GuardProfile *profile=profile_by_id(id);
        if(!profile)continue;
        axis[id-1u]=secondary?profile->independent_secondary:
                               profile->independent_primary;
    }
    return alpha_axis_matches(axis,lux_tenths);
}
/* Diagnostic-only probe: does not change the running classifier, interlock,
 * recovery or calibration. Incomplete calibration is never certified. */
uint8_t guard_runtime_alpha_joint_probe(uint32_t first,uint32_t second) {
    if(!ABVM_ALPHA_MODE||!guard_runtime_alpha_independent_ready())return 0u;
    AlphaJointProbeProfile profiles[ALPHA_JOINT_COUNT]={{0}};
    for(uint8_t id=1u;id<=ALPHA_JOINT_COUNT;++id) {
        GuardProfile *p=profile_by_id(id);
        if(!p)return 0u;
        AlphaAxisProfile *a=&p->independent_primary,*b=&p->independent_secondary;
        profiles[id-1u]=(AlphaJointProbeProfile){
            a->center,b->center,a->tolerance,b->tolerance,
            a->calibrated&&b->calibrated};
    }
    return alpha_joint_probe(profiles,first,second);
}
/* Host-only joint experiment: compare only fully captured pairs. A partial
 * dataset cannot exclude an uncaptured physical scene; never use this to
 * authorize device output. Unequal masks are not comparable. */
static uint8_t alpha_joint_known_pairs_lab(uint32_t first,uint32_t second) {
    if(!ABVM_ALPHA_MODE || !guard.dual_sensor) return 0u;
    uint16_t a=guard_runtime_independent_calibration_mask(false);
    uint16_t b=guard_runtime_independent_calibration_mask(true);
    if(!a || a!=b) return 0u;
    AlphaJointProbeProfile profiles[ALPHA_JOINT_COUNT]={{0}};
    for(uint8_t id=1u;id<=ALPHA_JOINT_COUNT;++id) {
        GuardProfile *p=profile_by_id(id);
        if(!p)return 0u;
        AlphaAxisProfile *x=&p->independent_primary,*y=&p->independent_secondary;
        profiles[id-1u]=(AlphaJointProbeProfile){x->center,y->center,
            x->tolerance,y->tolerance,x->calibrated&&y->calibrated};
    }
    return alpha_joint_probe(profiles,first,second);
}
static bool alpha_axis_inside(const AlphaAxisProfile *axis,uint32_t lux,
                              uint32_t hysteresis) {
    if(!axis||!axis->calibrated)return false;
    uint32_t low=axis->low>hysteresis?axis->low-hysteresis:0u;
    uint64_t high=(uint64_t)axis->high+hysteresis;
    return lux>=low&&(uint64_t)lux<=high;
}
static bool inside_alpha_dual(const GuardProfile *profile,
                              uint32_t lux1_tenths,uint32_t lux2_tenths,
                              bool widened) {
    if(!profile)return false;
    /* Lab only. No old widened one-axis fallback in joint mode: an
     * uncertain pair must not preserve a previously active scene. */
    if(ABVM_ALPHA_JOINT_EXPERIMENT)
        return alpha_joint_known_pairs_lab(lux1_tenths,lux2_tenths)==profile->id;
    uint16_t primary=independent_axis_mask(false,lux1_tenths);
    uint16_t secondary=independent_axis_mask(true,lux2_tenths);
    /* Partial datasets have unknown scenes. Require both independent axes to
     * agree until every scene is measured; no single-axis guess/recovery. */
    bool complete=guard_runtime_alpha_independent_ready();
    uint8_t a=alpha_unique(primary),b=alpha_unique(secondary);
    uint8_t id=complete?alpha_decide(primary,secondary):(a&&a==b?a:0u);
    if(id)return id==profile->id;
    if(!widened)return false;
    if(!complete)return false;

    /* Hysteresis may keep the current state only when neither sensor uniquely
     * contradicts it. An ambiguous or out-of-range partner does not veto the
     * uniquely healthy sensor. */
    uint8_t primary_id=alpha_unique(primary);
    uint8_t secondary_id=alpha_unique(secondary);
    if((primary_id&&primary_id!=profile->id)||
       (secondary_id&&secondary_id!=profile->id))
        return false;
    return alpha_axis_inside(&profile->independent_primary,lux1_tenths,
                             profile->hysteresis)||
           alpha_axis_inside(&profile->independent_secondary,lux2_tenths,
                             profile->hysteresis);
}
static bool cooldown_active(const GuardProfile *profile,uint32_t now) {
    return profile&&profile->cooldown_ms&&profile->next_allowed&&
           !reached(now,profile->next_allowed);
}
static bool whisper_route_active(const AbvmVm *vm) {
    return vm && vm->status == ABVM_STATUS_RUNNING &&
           (vm->route_id == GUARD_ROUTE_WHISPER ||
            vm->route_id == GUARD_ROUTE_WHISPER_REPEAT);
}
static bool targeted_route_active(const AbvmVm *vm) {
    return vm && vm->status == ABVM_STATUS_RUNNING &&
           (vm->route_id == 9u ||
            vm->route_id == GUARD_ROUTE_TARGETED_REPEAT);
}
static bool inside_single(const GuardProfile *profile, uint32_t lux, bool widened) {
    uint32_t low = profile->low;
    uint32_t high = profile->high;
    if (widened) {
        low = profile->hysteresis > low ? 0u : low - profile->hysteresis;
        high += profile->hysteresis;
    }
    return lux >= low && lux <= high;
}
static uint64_t magnitude_i64(int64_t value) {
    return value < 0 ? (uint64_t)(-(value + 1)) + 1u : (uint64_t)value;
}
static bool inside_dual(const GuardProfile *profile, uint32_t lux1_tenths,
                        uint32_t lux2_tenths, bool widened) {
    if (ABVM_ALPHA_MODE)
        return inside_alpha_dual(profile,lux1_tenths,lux2_tenths,widened);
    if (!profile->dual_calibrated) return false;
    uint64_t mean = (uint64_t)lux1_tenths + lux2_tenths;
    int64_t difference = (int64_t)lux2_tenths - (int64_t)lux1_tenths;
    int64_t mean_delta = (int64_t)mean - profile->mean_center_half_tenths;
    int64_t difference_delta = difference - profile->difference_center_tenths;
    uint64_t mean_tolerance = profile->mean_tolerance_half_tenths;
    uint64_t difference_tolerance = profile->difference_tolerance_tenths;
    if (widened) {
        mean_tolerance += (uint64_t)profile->hysteresis * 2u;
        difference_tolerance += profile->hysteresis;
    }
    if (!mean_tolerance || !difference_tolerance ||
        magnitude_i64(mean_delta) > mean_tolerance ||
        magnitude_i64(difference_delta) > difference_tolerance)
        return false;
    uint64_t mean_ratio = (magnitude_i64(mean_delta) * GUARD_RATIO_SCALE
                           + mean_tolerance / 2u) / mean_tolerance;
    uint64_t difference_ratio = (magnitude_i64(difference_delta) * GUARD_RATIO_SCALE
                                 + difference_tolerance / 2u) / difference_tolerance;
    return mean_ratio * mean_ratio + difference_ratio * difference_ratio
           <= (uint64_t)GUARD_RATIO_SCALE * GUARD_RATIO_SCALE;
}
static bool inside(const GuardProfile *profile, uint32_t lux,
                   uint32_t lux1_tenths, uint32_t lux2_tenths,
                   bool dual, bool widened) {
    if (dual != guard.dual_sensor) return false;
    return dual
        ? inside_dual(profile, lux1_tenths, lux2_tenths, widened)
        : inside_single(profile, lux, widened);
}
static GuardProfile *unique_match(uint32_t lux, uint32_t lux1_tenths,
                                  uint32_t lux2_tenths, bool dual,
                                  uint8_t *matches_out) {
    if (dual && ABVM_ALPHA_MODE) {
        if(ABVM_ALPHA_JOINT_EXPERIMENT) {
            uint8_t id=alpha_joint_known_pairs_lab(lux1_tenths,lux2_tenths);
            /* Zero means unknown OR ambiguous; either is fail-closed. */
            if(matches_out)*matches_out=id?1u:2u;
            return id?profile_by_id(id):NULL;
        }
        uint16_t primary=independent_axis_mask(false,lux1_tenths);
        uint16_t secondary=independent_axis_mask(true,lux2_tenths);
        uint8_t a=alpha_unique(primary),b=alpha_unique(secondary);
        uint8_t id=guard_runtime_alpha_independent_ready()?
            alpha_decide(primary,secondary):(a&&a==b?a:0u);
        if(matches_out)*matches_out=id?1u:((primary|secondary)?2u:0u);
        return id?profile_by_id(id):NULL;
    }
    GuardProfile *match = NULL;
    uint8_t matches = 0u;
    for (uint8_t i = 0; i < GUARD_PROFILE_COUNT; ++i)
        if (inside(&guard.profiles[i], lux, lux1_tenths, lux2_tenths,
                   dual, false)) {
            match = &guard.profiles[i];
            ++matches;
        }
    if (matches_out) *matches_out = matches;
    return matches == 1u ? match : NULL;
}
static uint16_t dual_pair_candidate_mask(uint32_t lux1_tenths,
                                         uint32_t lux2_tenths) {
    uint16_t candidates = 0u;
    for (uint8_t i = 0u; i < GUARD_PROFILE_COUNT; ++i)
        if (inside_dual(&guard.profiles[i], lux1_tenths, lux2_tenths, false))
            candidates |= (uint16_t)(1u << i);
    return candidates;
}
static uint8_t candidate_count(uint16_t candidates) {
    uint8_t count = 0u;
    for (uint8_t i = 0u; i < GUARD_PROFILE_COUNT; ++i)
        if (candidates & (uint16_t)(1u << i)) ++count;
    return count;
}
static GuardProfile *single_candidate(uint16_t candidates) {
    if (candidate_count(candidates) != 1u) return NULL;
    for (uint8_t i = 0u; i < GUARD_PROFILE_COUNT; ++i)
        if (candidates & (uint16_t)(1u << i))
            return &guard.profiles[i];
    return NULL;
}
static void fit_photocell_ranges(bool second) {
    uint8_t order[GUARD_PROFILE_COUNT];
    uint8_t count=0u;
    for(uint8_t i=0u;i<GUARD_PROFILE_COUNT;++i) {
        GuardProfile *profile=&guard.profiles[i];
        bool *calibrated=second?&profile->photocell2_calibrated:
                                  &profile->photocell_calibrated;
        uint16_t center=second?profile->photocell2_center:
                               profile->photocell_center;
        uint16_t tolerance=second?profile->photocell2_tolerance:
                                  profile->photocell_tolerance;
        if(!*calibrated)continue;
        uint32_t low=center>tolerance?(uint32_t)center-tolerance:0u;
        uint32_t high=(uint32_t)center+tolerance;
        if(high>GUARD_PHOTOCELL_ADC_MAX)high=GUARD_PHOTOCELL_ADC_MAX;
        if(second) {
            profile->photocell2_low=(uint16_t)low;
            profile->photocell2_high=(uint16_t)high;
        } else {
            profile->photocell_low=(uint16_t)low;
            profile->photocell_high=(uint16_t)high;
        }
        uint8_t at=count;
        while(at>0u) {
            GuardProfile *previous=&guard.profiles[order[at-1u]];
            uint16_t previous_center=second?previous->photocell2_center:
                                             previous->photocell_center;
            if(previous_center<=center)break;
            order[at]=order[at-1u];
            --at;
        }
        order[at]=i;
        ++count;
    }
    for(uint8_t i=1u;i<count;++i) {
        GuardProfile *left=&guard.profiles[order[i-1u]];
        GuardProfile *right=&guard.profiles[order[i]];
        uint16_t left_center=second?left->photocell2_center:
                                    left->photocell_center;
        uint16_t right_center=second?right->photocell2_center:
                                     right->photocell_center;
        uint16_t left_high=second?left->photocell2_high:left->photocell_high;
        uint16_t right_low=second?right->photocell2_low:right->photocell_low;
        if(left_center==right_center||left_high<right_low)continue;
        uint32_t middle=((uint32_t)left_center+right_center)/2u;
        if(middle<right_low)middle=right_low;
        if(middle>left_high)middle=left_high;
        if(second) {
            left->photocell2_high=(uint16_t)middle;
            right->photocell2_low=(uint16_t)(middle+1u);
        } else {
            left->photocell_high=(uint16_t)middle;
            right->photocell_low=(uint16_t)(middle+1u);
        }
    }
}
static GuardProfile *unique_dual_photocell_match(
    uint16_t adc1,uint16_t adc2,uint16_t candidates,
    uint8_t *matches_out) {
    GuardProfile *match=NULL;
    uint8_t matches=0u;
    /* LDRs may only narrow a non-empty BH1750 candidate set. If any remaining
     * candidate lacks either LDR calibration, do not silently drop it. */
    if(!candidates) {
        if(matches_out)*matches_out=0u;
        return NULL;
    }
    for(uint8_t i=0u;i<GUARD_PROFILE_COUNT;++i)
        if((candidates&(uint16_t)(1u<<i))&&
           (!guard.profiles[i].photocell_calibrated||
            !guard.profiles[i].photocell2_calibrated)) {
            if(matches_out)*matches_out=0u;
            return NULL;
        }
    for(uint8_t i=0u;i<GUARD_PROFILE_COUNT;++i) {
        if(!(candidates&(uint16_t)(1u<<i)))continue;
        GuardProfile *profile=&guard.profiles[i];
        if(adc1>=profile->photocell_low&&adc1<=profile->photocell_high&&
           adc2>=profile->photocell2_low&&adc2<=profile->photocell2_high) {
            match=profile;
            ++matches;
        }
    }
    if(matches_out)*matches_out=matches;
    return matches==1u?match:NULL;
}
static GuardProfile *unique_pair_or_photocell_match(
    uint32_t lux,uint32_t lux1_tenths,uint32_t lux2_tenths,
    bool photocell1_valid,uint16_t photocell1_adc,
    bool photocell2_valid,uint16_t photocell2_adc,uint8_t *matches_out) {
    (void)lux;
    if(ABVM_ALPHA_MODE)
        return unique_match(lux,lux1_tenths,lux2_tenths,true,matches_out);
    uint16_t candidates=dual_pair_candidate_mask(lux1_tenths,lux2_tenths);
    uint8_t matches=candidate_count(candidates);
    GuardProfile *match=single_candidate(candidates);
    if(matches==1u) {
        if(matches_out)*matches_out=1u;
        return match;
    }
    /* A no-match BH1750 reading is unknown, not a photocell fallback case. */
    if(matches>1u&&guard.photocell_experiment&&
       photocell1_valid&&photocell2_valid) {
        uint8_t photo_matches=0u;
        GuardProfile *photo=unique_dual_photocell_match(
            photocell1_adc,photocell2_adc,candidates,&photo_matches);
        if(photo_matches==1u) {
            if(matches_out)*matches_out=1u;
            return photo;
        }
    }
    if(matches_out)*matches_out=matches;
    return NULL;
}
bool guard_runtime_profile_matches(uint8_t profile_id,uint32_t lux_tenths) {
    uint8_t matches=0u;
    GuardProfile *profile=unique_match(lux_tenths,0u,0u,false,&matches);
    return matches==1u&&profile&&profile->id==profile_id;
}
bool guard_runtime_profile_matches_pair(uint8_t profile_id,
                                        uint32_t lux1_tenths,
                                        uint32_t lux2_tenths) {
    if (!guard.dual_sensor) return false;
    uint32_t mean_tenths=(uint32_t)(((uint64_t)lux1_tenths+
                                     lux2_tenths+1u)/2u);
    uint8_t matches=0u;
    GuardProfile *profile=unique_match(mean_tenths,lux1_tenths,
                                       lux2_tenths,true,&matches);
    return matches==1u&&profile&&profile->id==profile_id;
}
static bool project_pair_profile(const GuardProfile *profile,bool secondary,
                                 uint32_t *center,uint32_t *radius) {
    if(!profile||!profile->dual_calibrated||!center||!radius)return false;
    int64_t sum=(int64_t)profile->mean_center_half_tenths;
    int64_t difference=(int64_t)profile->difference_center_tenths;
    int64_t doubled=secondary?sum+difference:sum-difference;
    if(doubled<0)return false;
    *center=(uint32_t)((doubled+1)/2);
    /* The paired classifier uses an ellipse in (L1+L2,L2-L1).  This
     * conservative projection encloses the full ellipse on either raw sensor
     * axis, with one extra tenth for integer rounding. */
    uint64_t axis_sum=(uint64_t)profile->mean_tolerance_half_tenths+
                      profile->difference_tolerance_tenths;
    uint64_t projected=(axis_sum+1u)/2u+1u;
    if(projected>UINT32_MAX)return false;
    *radius=(uint32_t)projected;
    return true;
}
static uint8_t unique_axis_profile(bool secondary,uint32_t lux_tenths) {
    if(ABVM_ALPHA_MODE)
        return alpha_unique(independent_axis_mask(secondary,lux_tenths));
    uint8_t matches=0u,match_id=0u;
    for(uint8_t i=0u;i<GUARD_PROFILE_COUNT;++i) {
        GuardProfile *profile=&guard.profiles[i];
        uint32_t center,radius;
        if(!project_pair_profile(profile,secondary,&center,&radius))continue;
        uint64_t low=center>radius?(uint64_t)center-radius:0u;
        uint64_t high=(uint64_t)center+radius;
        if((uint64_t)lux_tenths>=low&&(uint64_t)lux_tenths<=high) {
            match_id=profile->id;
            ++matches;
        }
    }
    return matches==1u?match_id:0u;
}
bool guard_runtime_profile_matches_primary(uint8_t profile_id,
                                           uint32_t lux1_tenths) {
    return guard.dual_sensor&&profile_id>0u&&profile_id<=GUARD_PROFILE_COUNT&&
           unique_axis_profile(false,lux1_tenths)==profile_id;
}
bool guard_runtime_profile_matches_secondary(uint8_t profile_id,
                                             uint32_t lux2_tenths) {
    return guard.dual_sensor&&profile_id>0u&&profile_id<=GUARD_PROFILE_COUNT&&
           unique_axis_profile(true,lux2_tenths)==profile_id;
}
uint8_t guard_runtime_unique_primary_profile(uint32_t lux1_tenths) {
    return guard.dual_sensor?unique_axis_profile(false,lux1_tenths):0u;
}
uint8_t guard_runtime_unique_secondary_profile(uint32_t lux2_tenths) {
    return guard.dual_sensor?unique_axis_profile(true,lux2_tenths):0u;
}
bool guard_runtime_dual_sensor_enabled(void) { return guard.dual_sensor; }
bool guard_runtime_photocell_enabled(void) {
    return guard.dual_sensor&&guard.photocell_experiment;
}
uint16_t guard_runtime_independent_calibration_mask(bool secondary) {
    uint16_t mask=0u;
    if(!ABVM_ALPHA_MODE||!guard.dual_sensor)return 0u;
    for(uint8_t id=1u;id<=GUARD_PROFILE_COUNT;++id) {
        GuardProfile *profile=profile_by_id(id);
        if(profile&&(secondary?profile->independent_secondary.calibrated:
                              profile->independent_primary.calibrated))
            mask|=(uint16_t)(1u<<(id-1u));
    }
    return mask;
}
uint16_t guard_runtime_independent_axis_matches(bool secondary,
                                                uint32_t lux_tenths) {
    if(!ABVM_ALPHA_MODE||!guard.dual_sensor)return 0u;
    return independent_axis_mask(secondary,lux_tenths);
}
bool guard_runtime_alpha_independent_ready(void) {
    if(!ABVM_ALPHA_MODE)return true;
    return guard.dual_sensor&&
        guard_runtime_independent_calibration_mask(false)==0x01ffu&&
        guard_runtime_independent_calibration_mask(true)==0x01ffu;
}
bool guard_runtime_get_profile_independent_calibration(uint8_t profile_id,
    bool secondary,uint32_t *center,uint32_t *tolerance,bool *calibrated) {
    GuardProfile *profile=profile_by_id(profile_id);
    if(!ABVM_ALPHA_MODE||!guard.dual_sensor||!profile||!center||
       !tolerance||!calibrated)return false;
    const AlphaAxisProfile *axis=secondary?&profile->independent_secondary:
                                             &profile->independent_primary;
    *center=axis->center;
    *tolerance=axis->tolerance;
    *calibrated=axis->calibrated;
    return true;
}
bool guard_runtime_validate_independent_calibrations_mask(
    uint16_t mask1,const uint32_t centers1[9],const uint32_t tolerances1[9],
    uint16_t mask2,const uint32_t centers2[9],const uint32_t tolerances2[9]) {
    if(!ABVM_ALPHA_MODE||!guard.dual_sensor||
       ((mask1|mask2)&~0x01ffu)||
       (mask1&&(!centers1||!tolerances1))||
       (mask2&&(!centers2||!tolerances2))||!(mask1|mask2))
        return false;
    for(uint8_t i=0u;i<GUARD_PROFILE_COUNT;++i) {
        if((mask1&(uint16_t)(1u<<i))&&
           (centers1[i]>10000000u||!tolerances1[i]||
            tolerances1[i]>10000000u))return false;
        if((mask2&(uint16_t)(1u<<i))&&
           (centers2[i]>10000000u||!tolerances2[i]||
            tolerances2[i]>10000000u))return false;
    }
    return true;
}
bool guard_runtime_set_independent_calibrations_mask(
    uint16_t mask1,const uint32_t centers1[9],const uint32_t tolerances1[9],
    uint16_t mask2,const uint32_t centers2[9],const uint32_t tolerances2[9]) {
    if(!guard_runtime_validate_independent_calibrations_mask(
            mask1,centers1,tolerances1,mask2,centers2,tolerances2))
        return false;
    AlphaAxisProfile primary[ALPHA_PROFILE_COUNT]={{0}};
    AlphaAxisProfile secondary[ALPHA_PROFILE_COUNT]={{0}};
    for(uint8_t id=1u;id<=GUARD_PROFILE_COUNT;++id) {
        GuardProfile *profile=profile_by_id(id);
        if(!profile)return false;
        primary[id-1u]=profile->independent_primary;
        secondary[id-1u]=profile->independent_secondary;
        uint8_t index=(uint8_t)(id-1u);
        if(mask1&(uint16_t)(1u<<index))
            primary[index]=(AlphaAxisProfile){
                .center=centers1[index],.tolerance=tolerances1[index],
                .calibrated=true
            };
        if(mask2&(uint16_t)(1u<<index))
            secondary[index]=(AlphaAxisProfile){
                .center=centers2[index],.tolerance=tolerances2[index],
                .calibrated=true
            };
    }
    alpha_fit_axis(primary);
    alpha_fit_axis(secondary);
    for(uint8_t id=1u;id<=GUARD_PROFILE_COUNT;++id) {
        GuardProfile *profile=profile_by_id(id);
        profile->independent_primary=primary[id-1u];
        profile->independent_secondary=secondary[id-1u];
    }
    return true;
}
uint16_t guard_runtime_dual_calibration_mask(void) {
    uint16_t mask = 0u;
    if (!guard.dual_sensor) return 0u;
    for (uint8_t i = 0; i < GUARD_PROFILE_COUNT; ++i)
        if (guard.profiles[i].dual_calibrated)
            mask |= (uint16_t)(1u << i);
    return mask;
}
bool guard_runtime_profile_pair_calibrated(uint8_t profile_id) {
    GuardProfile *profile = profile_by_id(profile_id);
    return guard.dual_sensor && profile && profile->dual_calibrated;
}
bool guard_runtime_get_profile_pair_calibration(uint8_t profile_id,
    uint32_t *mean_center, uint32_t *mean_tolerance,
    int32_t *difference_center, uint32_t *difference_tolerance) {
    GuardProfile *profile = profile_by_id(profile_id);
    if (!guard.dual_sensor || !profile || !mean_center || !mean_tolerance ||
        !difference_center || !difference_tolerance)
        return false;
    *mean_center = profile->mean_center_half_tenths;
    *mean_tolerance = profile->mean_tolerance_half_tenths;
    *difference_center = profile->difference_center_tenths;
    *difference_tolerance = profile->difference_tolerance_tenths;
    return true;
}
uint16_t guard_runtime_photocell_calibration_mask(void) {
    uint16_t mask=0u;
    if(!guard_runtime_photocell_enabled())return 0u;
    for(uint8_t i=0u;i<GUARD_PROFILE_COUNT;++i)
        if(guard.profiles[i].photocell_calibrated)
            mask|=(uint16_t)(1u<<i);
    return mask;
}
bool guard_runtime_get_profile_photocell_calibration(uint8_t profile_id,
    uint16_t *center,uint16_t *tolerance,bool *calibrated) {
    GuardProfile *profile=profile_by_id(profile_id);
    if(!guard_runtime_photocell_enabled()||!profile||!center||!tolerance||
       !calibrated)return false;
    *center=profile->photocell_center;
    *tolerance=profile->photocell_tolerance;
    *calibrated=profile->photocell_calibrated;
    return true;
}
bool guard_runtime_get_profile_photocell2_calibration(uint8_t profile_id,
    uint16_t *center,uint16_t *tolerance,bool *calibrated) {
    GuardProfile *profile=profile_by_id(profile_id);
    if(!guard_runtime_photocell_enabled()||!profile||!center||!tolerance||
       !calibrated)return false;
    *center=profile->photocell2_center;
    *tolerance=profile->photocell2_tolerance;
    *calibrated=profile->photocell2_calibrated;
    return true;
}
bool guard_runtime_profile_matches_photocells(uint8_t profile_id,
    uint16_t adc1,uint16_t adc2) {
    if(!guard_runtime_photocell_enabled()||profile_id<1u||
       profile_id>GUARD_PROFILE_COUNT)return false;
    uint8_t matches=0u,match_id=0u;
    for(uint8_t i=0u;i<GUARD_PROFILE_COUNT;++i) {
        GuardProfile *profile=&guard.profiles[i];
        if(!profile->dual_calibrated)continue;
        /* A missing calibration could hide another valid match, so it cannot
         * be treated as evidence that the observed photocell pair is unique. */
        if(!profile->photocell_calibrated||
           !profile->photocell2_calibrated)return false;
        if(adc1>=profile->photocell_low&&adc1<=profile->photocell_high&&
           adc2>=profile->photocell2_low&&adc2<=profile->photocell2_high) {
            match_id=profile->id;
            ++matches;
        }
    }
    return matches==1u&&match_id==profile_id;
}
bool guard_runtime_set_profile_photocell_centers_mask(
    uint16_t update_mask,const uint16_t centers[GUARD_PROFILE_COUNT]) {
    if(!guard_runtime_photocell_enabled()||!update_mask||
       (update_mask&(uint16_t)~0x01ffu)||!centers)return false;
    for(uint8_t i=0u;i<GUARD_PROFILE_COUNT;++i)
        if((update_mask&(uint16_t)(1u<<i))&&
           centers[i]>GUARD_PHOTOCELL_ADC_MAX)return false;
    for(uint8_t i=0u;i<GUARD_PROFILE_COUNT;++i)if(update_mask&(1u<<i)) {
        guard.profiles[i].photocell_center=centers[i];
        guard.profiles[i].photocell_calibrated=true;
    }
    fit_photocell_ranges(false);
    return true;
}
bool guard_runtime_set_profile_photocell2_calibrations_mask(
    uint16_t update_mask,const uint16_t centers[GUARD_PROFILE_COUNT],
    const uint16_t tolerances[GUARD_PROFILE_COUNT]) {
    if(!guard_runtime_photocell_enabled()||!update_mask||
       (update_mask&(uint16_t)~0x01ffu)||!centers||!tolerances)return false;
    for(uint8_t i=0u;i<GUARD_PROFILE_COUNT;++i)
        if((update_mask&(uint16_t)(1u<<i))&&
           (centers[i]>GUARD_PHOTOCELL_ADC_MAX||!tolerances[i]||
            tolerances[i]>GUARD_PHOTOCELL_ADC_MAX))return false;
    for(uint8_t i=0u;i<GUARD_PROFILE_COUNT;++i)if(update_mask&(1u<<i)) {
        guard.profiles[i].photocell2_center=centers[i];
        guard.profiles[i].photocell2_tolerance=tolerances[i];
        guard.profiles[i].photocell2_calibrated=true;
    }
    fit_photocell_ranges(true);
    return true;
}
bool guard_runtime_set_profile_photocell_pair_calibrations_mask(
    uint16_t update_mask,const uint16_t centers[GUARD_PROFILE_COUNT],
    const uint16_t tolerances[GUARD_PROFILE_COUNT],
    const uint16_t centers2[GUARD_PROFILE_COUNT],
    const uint16_t tolerances2[GUARD_PROFILE_COUNT]) {
    if(!guard_runtime_photocell_enabled()||!update_mask||
       (update_mask&(uint16_t)~0x01ffu)||!centers||!tolerances||
       !centers2||!tolerances2)return false;
    for(uint8_t i=0u;i<GUARD_PROFILE_COUNT;++i) {
        if(!(update_mask&(uint16_t)(1u<<i)))continue;
        if(centers[i]>GUARD_PHOTOCELL_ADC_MAX||!tolerances[i]||
           tolerances[i]>GUARD_PHOTOCELL_ADC_MAX||
           centers2[i]>GUARD_PHOTOCELL_ADC_MAX||!tolerances2[i]||
           tolerances2[i]>GUARD_PHOTOCELL_ADC_MAX)return false;
    }
    /* Validate every requested value before changing either channel, so a
     * malformed second LDR can never leave a half-updated RAM calibration. */
    for(uint8_t i=0u;i<GUARD_PROFILE_COUNT;++i) {
        if(!(update_mask&(uint16_t)(1u<<i)))continue;
        GuardProfile *profile=&guard.profiles[i];
        profile->photocell_center=centers[i];
        profile->photocell_tolerance=tolerances[i];
        profile->photocell_calibrated=true;
        profile->photocell2_center=centers2[i];
        profile->photocell2_tolerance=tolerances2[i];
        profile->photocell2_calibrated=true;
    }
    fit_photocell_ranges(false);
    fit_photocell_ranges(true);
    return true;
}
bool guard_runtime_set_profile_photocell_tolerances_mask(
    uint16_t update_mask,const uint16_t tolerances[GUARD_PROFILE_COUNT]) {
    if(!guard_runtime_photocell_enabled()||!update_mask||
       (update_mask&(uint16_t)~0x01ffu)||!tolerances)return false;
    for(uint8_t i=0u;i<GUARD_PROFILE_COUNT;++i)
        if((update_mask&(uint16_t)(1u<<i))&&
           (!tolerances[i]||tolerances[i]>GUARD_PHOTOCELL_ADC_MAX))
            return false;
    for(uint8_t i=0u;i<GUARD_PROFILE_COUNT;++i)
        if(update_mask&(1u<<i))
            guard.profiles[i].photocell_tolerance=tolerances[i];
    fit_photocell_ranges(false);
    return true;
}
bool guard_runtime_validate_profile_pair_centers_mask(uint16_t calibrated_mask,
    const uint32_t mean_centers[GUARD_PROFILE_COUNT],
    const int32_t difference_centers[GUARD_PROFILE_COUNT]) {
    uint32_t mean_tolerances[GUARD_PROFILE_COUNT];
    uint32_t difference_tolerances[GUARD_PROFILE_COUNT];
    if (!guard.dual_sensor || !mean_centers || !difference_centers)
        return false;
    for (uint8_t i = 0; i < GUARD_PROFILE_COUNT; ++i) {
        mean_tolerances[i] = guard.profiles[i].mean_tolerance_half_tenths;
        difference_tolerances[i] = guard.profiles[i].difference_tolerance_tenths;
    }
    return guard_runtime_validate_profile_pair_calibrations_mask(
        calibrated_mask, mean_centers, mean_tolerances, difference_centers,
        difference_tolerances);
}
bool guard_runtime_validate_profile_pair_calibration_values_mask(
    uint16_t calibrated_mask,
    const uint32_t mean_centers[GUARD_PROFILE_COUNT],
    const uint32_t mean_tolerances[GUARD_PROFILE_COUNT],
    const int32_t difference_centers[GUARD_PROFILE_COUNT],
    const uint32_t difference_tolerances[GUARD_PROFILE_COUNT]) {
    if (!guard.dual_sensor || !mean_centers || !mean_tolerances ||
        !difference_centers || !difference_tolerances ||
        (calibrated_mask & (uint16_t)~0x01ffu))
        return false;
    for (uint8_t i = 0; i < GUARD_PROFILE_COUNT; ++i) {
        if (mean_centers[i] > 20000000u ||
            difference_centers[i] < -10000000 ||
            difference_centers[i] > 10000000 ||
            !mean_tolerances[i] || mean_tolerances[i] > 20000000u ||
            !difference_tolerances[i] ||
            difference_tolerances[i] > 10000000u)
            return false;
    }
    return true;
}
bool guard_runtime_validate_profile_pair_calibrations_mask(
    uint16_t calibrated_mask,
    const uint32_t mean_centers[GUARD_PROFILE_COUNT],
    const uint32_t mean_tolerances[GUARD_PROFILE_COUNT],
    const int32_t difference_centers[GUARD_PROFILE_COUNT],
    const uint32_t difference_tolerances[GUARD_PROFILE_COUNT]) {
    if (!guard_runtime_validate_profile_pair_calibration_values_mask(
            calibrated_mask, mean_centers, mean_tolerances,
            difference_centers, difference_tolerances))
        return false;
    for (uint8_t i = 0; i < GUARD_PROFILE_COUNT; ++i) {
        if (!(calibrated_mask & (uint16_t)(1u << i))) continue;
        for (uint8_t j = (uint8_t)(i + 1u); j < GUARD_PROFILE_COUNT; ++j) {
            if (!(calibrated_mask & (uint16_t)(1u << j))) continue;
            uint64_t mean_clearance =
                (uint64_t)mean_tolerances[i] + mean_tolerances[j] + 20u;
            uint64_t difference_clearance =
                (uint64_t)difference_tolerances[i] +
                difference_tolerances[j] + 10u;
            if (!mean_clearance || !difference_clearance) return false;
            uint64_t mean_ratio =
                (magnitude_i64((int64_t)mean_centers[i] -
                               mean_centers[j]) *
                 GUARD_RATIO_SCALE + mean_clearance / 2u) / mean_clearance;
            uint64_t difference_ratio =
                (magnitude_i64((int64_t)difference_centers[i] -
                               difference_centers[j]) *
                 GUARD_RATIO_SCALE + difference_clearance / 2u) /
                 difference_clearance;
            if (mean_ratio <= GUARD_RATIO_SCALE &&
                difference_ratio <= GUARD_RATIO_SCALE &&
                mean_ratio * mean_ratio + difference_ratio * difference_ratio <=
                    (uint64_t)GUARD_RATIO_SCALE * GUARD_RATIO_SCALE)
                return false;
        }
    }
    return true;
}
bool guard_runtime_validate_profile_pair_centers(
    const uint32_t mean_centers[GUARD_PROFILE_COUNT],
    const int32_t difference_centers[GUARD_PROFILE_COUNT]) {
    return guard_runtime_validate_profile_pair_centers_mask(
        0x01ffu, mean_centers, difference_centers);
}
bool guard_runtime_set_profile_pair_centers_mask(
    uint16_t update_mask,
    const uint32_t mean_centers[GUARD_PROFILE_COUNT],
    const int32_t difference_centers[GUARD_PROFILE_COUNT]) {
    if (!guard.dual_sensor || !mean_centers || !difference_centers)
        return false;
    uint32_t mean_tolerances[GUARD_PROFILE_COUNT];
    uint32_t difference_tolerances[GUARD_PROFILE_COUNT];
    for (uint8_t i = 0; i < GUARD_PROFILE_COUNT; ++i) {
        mean_tolerances[i] = guard.profiles[i].mean_tolerance_half_tenths;
        difference_tolerances[i] = guard.profiles[i].difference_tolerance_tenths;
    }
    return guard_runtime_set_profile_pair_calibrations_mask(update_mask,
        mean_centers, mean_tolerances, difference_centers,
        difference_tolerances);
}
bool guard_runtime_set_profile_pair_calibrations_mask(
    uint16_t update_mask,
    const uint32_t mean_centers[GUARD_PROFILE_COUNT],
    const uint32_t mean_tolerances[GUARD_PROFILE_COUNT],
    const int32_t difference_centers[GUARD_PROFILE_COUNT],
    const uint32_t difference_tolerances[GUARD_PROFILE_COUNT]) {
    if (!guard.dual_sensor || !update_mask ||
        (update_mask & (uint16_t)~0x01ffu) || !mean_centers ||
        !mean_tolerances || !difference_centers || !difference_tolerances)
        return false;
    uint16_t calibrated_mask =
        (uint16_t)(guard_runtime_dual_calibration_mask() | update_mask);
    /* Keep measured/imported overlaps. The classifier treats them as multiple
     * primary candidates; it never lets the LDRs select outside that set. */
    if (!guard_runtime_validate_profile_pair_calibration_values_mask(
            calibrated_mask, mean_centers, mean_tolerances,
            difference_centers, difference_tolerances))
        return false;
    for (uint8_t i = 0; i < GUARD_PROFILE_COUNT; ++i) {
        if (!(update_mask & (uint16_t)(1u << i))) continue;
        guard.profiles[i].mean_center_half_tenths = mean_centers[i];
        guard.profiles[i].mean_tolerance_half_tenths = mean_tolerances[i];
        guard.profiles[i].difference_center_tenths = difference_centers[i];
        guard.profiles[i].difference_tolerance_tenths =
            difference_tolerances[i];
        guard.profiles[i].dual_calibrated = true;
    }
    return true;
}
bool guard_runtime_set_profile_pair_centers_batch(
    const uint32_t mean_centers[GUARD_PROFILE_COUNT],
    const int32_t difference_centers[GUARD_PROFILE_COUNT]) {
    return guard_runtime_set_profile_pair_centers_mask(
        0x01ffu, mean_centers, difference_centers);
}
bool guard_runtime_validate_profile_pair_center(uint8_t profile_id,
    uint32_t mean_center, int32_t difference_center) {
    GuardProfile *profile = profile_by_id(profile_id);
    if (!guard.dual_sensor || !profile) return false;
    uint32_t means[GUARD_PROFILE_COUNT];
    int32_t differences[GUARD_PROFILE_COUNT];
    for (uint8_t i = 0; i < GUARD_PROFILE_COUNT; ++i) {
        means[i] = guard.profiles[i].mean_center_half_tenths;
        differences[i] = guard.profiles[i].difference_center_tenths;
    }
    uint8_t index = (uint8_t)(profile - guard.profiles);
    means[index] = mean_center;
    differences[index] = difference_center;
    uint16_t calibrated_mask =
        (uint16_t)(guard_runtime_dual_calibration_mask() |
                   (uint16_t)(1u << index));
    return guard_runtime_validate_profile_pair_centers_mask(
        calibrated_mask, means, differences);
}
bool guard_runtime_set_profile_pair_centers(uint8_t profile_id,
    uint32_t mean_center, int32_t difference_center) {
    GuardProfile *profile = profile_by_id(profile_id);
    if (!guard.dual_sensor || !profile) return false;
    if (!guard_runtime_validate_profile_pair_center(profile_id,
            mean_center, difference_center))
        return false;
    profile->mean_center_half_tenths = mean_center;
    profile->difference_center_tenths = difference_center;
    profile->dual_calibrated = true;
    return true;
}
static void emit(uint8_t type, uint8_t profile_id, uint16_t route_id,
                 uint8_t context, uint32_t lux, const char *reason) {
    guard.pending.type = type;
    guard.pending.profile_id = profile_id;
    guard.pending.stage = guard.stage;
    guard.pending.context = context;
    guard.pending.route_id = route_id;
    guard.pending.lux_tenths = lux;
    guard.pending.dual_sensor=guard.dual_sensor&&guard.last_pair_valid;
    guard.pending.lux1_tenths=guard.last_lux1_tenths;
    guard.pending.lux2_tenths=guard.last_lux2_tenths;
    guard.pending.difference_tenths=guard.last_difference_tenths;
    guard.pending.reason = reason;
    guard.event_pending = true;
}
static void fault(AbvmVm *vm, uint32_t now, const char *reason) {
    guard.running = false;
    guard.dc_then_login_pending = false;
    emit(GUARD_EVENT_FAULT, guard.active, 0u, 0u, 0u, reason);
    abvm_stop(vm, now);
}
static void execute(AbvmVm *vm, uint8_t profile_id, uint16_t route_id,
                    uint8_t context, uint32_t lux, uint32_t now,
                    const char *reason) {
    if (!abvm_start_route(vm, route_id, now)) {
        fault(vm, now, "route-start-failed");
        return;
    }
    emit(GUARD_EVENT_ROUTE, profile_id, route_id, context, lux, reason);
}
static void transition(AbvmVm *vm, uint8_t profile_id, uint32_t lux,
                       uint32_t now) {
    GuardProfile *profile = profile_by_id(profile_id);
    if (!profile) { fault(vm, now, "profile-missing"); return; }
    if (profile_id == guard.last_stable) return;
    guard.last_stable = profile_id;
    if(guard.manual_game_catchup&&profile_id!=5u)
        guard.manual_game_catchup=false;
    if(guard.whisper_pending&&profile_id!=guard.whisper_pending_profile)
        guard.whisper_pending=false;

    if (!guard.stage && profile_id >= 1u && profile_id <= 5u) {
        guard.stage = profile_id;
        execute(vm, profile_id, profile->route_id,
                profile_id == 2u ? 1u : 0u, lux, now,
                "start-at-current-state");
        return;
    }
    if (profile_id == 1u) {
        emit(GUARD_EVENT_DENIED, profile_id, 0u, 0u, lux,
             "desktop-only-valid-at-start");
        return;
    }
    if (profile_id == 2u) {
        guard.whisper_followup_pending=false;
        guard.whisper_was_active=false;
        if (guard.targeted_active || guard.stage >= 3u) {
            guard.stage = 2u;
            guard.targeted_active = false;
            guard.dc_then_login_pending = true;
            watchdog_advance(now);
            execute(vm, profile_id, GUARD_ROUTE_DC, 2u, lux, now,
                    "dc-fallback-to-stage-2");
        } else if (guard.stage == 1u) {
            guard.dc_then_login_pending = false;
            guard.stage = 2u;
            watchdog_advance(now);
            execute(vm, profile_id, profile->route_id, 1u, lux, now,
                    "stage-1-to-stage-2");
        } else emit(GUARD_EVENT_DENIED, profile_id, 0u, 0u, lux,
                    "login-or-dc-not-expected");
        return;
    }
    if (profile_id == 3u || profile_id == 4u) {
        uint8_t expected = (uint8_t)(profile_id - 1u);
        if (guard.stage != expected) {
            emit(GUARD_EVENT_DENIED, profile_id, 0u, 0u, lux,
                 "unexpected-ordered-stage");
            return;
        }
        guard.stage = profile_id;
        watchdog_advance(now);
        execute(vm, profile_id, profile->route_id, 0u, lux, now,
                "ordered-stage");
        return;
    }
    if (profile_id == 5u) {
        if (guard.targeted_active) {
            guard.targeted_active = false;
            emit(GUARD_EVENT_STATE, profile_id, 0u, 3u, lux,
                 "targeted-returned-to-game");
        } else if (guard.stage == 5u) {
            emit(GUARD_EVENT_STATE, profile_id, 0u, 0u, lux,
                 "game-reentry-after-unknown");
        } else if (guard.manual_game_catchup&&guard.stage==3u) {
            guard.manual_game_catchup=false;
            guard.stage=5u;
            watchdog_advance(now);
            execute(vm,profile_id,profile->route_id,0u,lux,now,
                    "manual-watchdog-game-catchup");
        } else if (guard.stage == 4u) {
            guard.stage = 5u;
            watchdog_advance(now);
            execute(vm, profile_id, profile->route_id, 0u, lux, now,
                    "stage-4-to-stage-5");
        } else emit(GUARD_EVENT_DENIED, profile_id, 0u, 0u, lux,
                    "game-not-expected");
        return;
    }
    if (profile_id == 6u || profile_id == 9u) {
        uint16_t targeted_route=profile_id==9u?
            GUARD_ROUTE_TARGETED_REPEAT:profile->route_id;
        if (cooldown_active(profile,now)) {
            /* Repeated targeting inside the cooldown window must not yank the
             * session out of Game again; the overlay is transient. */
            emit(GUARD_EVENT_DENIED, profile_id, 0u, 3u, lux,
                 "light-targeted-cooldown");
        } else if (guard.stage == 5u && !guard.targeted_active) {
            if (!abvm_interrupt_route(vm, targeted_route, now)) {
                fault(vm, now, "targeted-interrupt-failed");
                return;
            }
            guard.targeted_active = true;
            arm_light_whisper_cooldown(profile_id,now);
            emit(GUARD_EVENT_ROUTE, profile_id, targeted_route, 3u, lux,
                 profile_id==9u?"game-to-targeted-repeat-light-interrupt":
                                "game-to-targeted-new-light-interrupt");
        } else emit(GUARD_EVENT_DENIED, profile_id, 0u, 0u, lux,
                    "targeted-only-from-game");
        return;
    }
    if (profile_id == 7u || profile_id == 8u) {
        uint16_t whisper_route=profile_id==8u?
            GUARD_ROUTE_WHISPER_REPEAT:GUARD_ROUTE_WHISPER;
        if(profile->next_allowed&&!reached(now,profile->next_allowed)) {
            emit(GUARD_EVENT_DENIED,profile_id,0u,4u,lux,
                 "light-whisper-cooldown");
        } else if (vm->route_id == GUARD_ROUTE_WHISPER ||
            vm->route_id == GUARD_ROUTE_WHISPER_REPEAT) {
            emit(GUARD_EVENT_STATE, profile_id, 0u, 4u, lux,
                 "whisper-already-active");
        } else if (vm->route_id==GUARD_ROUTE_RESTART||
                   vm->route_id==GUARD_ROUTE_STARTUP||
                   vm->status!=ABVM_STATUS_RUNNING) {
            emit(GUARD_EVENT_DENIED,profile_id,0u,4u,lux,
                 "restart-cycle-has-priority");
            guard.active=guard.candidate=guard.last_stable=0u;
        } else if(guard.input_locked) {
            guard.whisper_pending=true;
            guard.whisper_pending_replaces_targeted=false;
            guard.whisper_pending_profile=profile_id;
            guard.whisper_pending_route=whisper_route;
            guard.whisper_pending_lux=lux;
            emit(GUARD_EVENT_STATE,profile_id,0u,4u,lux,
                 "whisper-waiting-input-release");
        } else {
            if (!abvm_interrupt_route(vm, whisper_route, now)) {
                fault(vm, now, "whisper-interrupt-failed");
                return;
            }
            guard.whisper_light_active = true;
            guard.whisper_light_route=whisper_route;
            arm_light_whisper_cooldown(profile_id,now);
            emit(GUARD_EVENT_ROUTE, profile_id, whisper_route, 4u, lux,
                 profile_id==8u?"game-to-whisper-repeat-light-interrupt":
                                "game-to-whisper-new-light-interrupt");
        }
    }
}

bool guard_runtime_init(const AbvmVm *vm) {
    memset(&guard, 0, sizeof(guard));
    uint16_t constant_id; const uint8_t *payload; uint32_t size;
    if (!abvm_find_constant(vm, ABVM_CONST_GUARD, &constant_id,
                            &payload, &size)) return false;
    (void)constant_id;
    if (!payload || size < 8u) return false;
    uint8_t version=payload[0];
    uint32_t profile_size=GUARD_PROFILE_SIZE_V1;
    if(version==GUARD_VERSION_V2||version==GUARD_VERSION_V3)
        profile_size=GUARD_PROFILE_SIZE_V2;
    else if(version==GUARD_VERSION_V4||version==GUARD_VERSION_V5)
        profile_size=GUARD_PROFILE_SIZE_V4;
    else if(version==GUARD_VERSION_V6||version==GUARD_VERSION_V7)
        profile_size=GUARD_PROFILE_SIZE_V6;
    else if(version==GUARD_VERSION_V8)
        profile_size=GUARD_PROFILE_SIZE_V8;
    uint32_t base_size=8u+GUARD_PROFILE_COUNT*profile_size;
    uint32_t cue_table_size=4u+GUARD_BUZZER_CUE_COUNT*GUARD_BUZZER_CUE_SIZE;
    bool has_system_cues=version==GUARD_VERSION_V5;
    if(version==GUARD_VERSION_V6||version==GUARD_VERSION_V7||
       version==GUARD_VERSION_V8) {
        if(size==base_size+cue_table_size)has_system_cues=true;
        else if(size==base_size)has_system_cues=false;
        else return false;
    }
    uint32_t expected_size=base_size+(has_system_cues?cue_table_size:0u);
    if ((version!=GUARD_VERSION_V1&&version!=GUARD_VERSION_V2&&
         version!=GUARD_VERSION_V3&&version!=GUARD_VERSION_V4&&
         version!=GUARD_VERSION_V5&&version!=GUARD_VERSION_V6&&
         version!=GUARD_VERSION_V7&&version!=GUARD_VERSION_V8) ||
        size != expected_size ||
        payload[1] != GUARD_PROFILE_COUNT || payload[2] > 1u ||
        (version<GUARD_VERSION_V3&&payload[3]) ||
        (version>=GUARD_VERSION_V3&&(!payload[3]||payload[3]>60u)))
        return false;
    guard.dual_sensor=version==GUARD_VERSION_V6||version==GUARD_VERSION_V7||
                      version==GUARD_VERSION_V8;
    guard.photocell_experiment=version==GUARD_VERSION_V8&&!ABVM_ALPHA_MODE;
    guard.sample_mode = payload[2];
    guard.watchdog_timeout_ms=version>=GUARD_VERSION_V3?
        (uint32_t)payload[3]*60000u:0u;
    guard.sensor_timeout_ms = read_u32_le(payload + 4u);
    if (guard.sensor_timeout_ms < 250u) return false;
    uint16_t seen = 0u;
    for (uint8_t i = 0; i < GUARD_PROFILE_COUNT; ++i) {
        const uint8_t *item = payload + 8u + (uint32_t)i * profile_size;
        GuardProfile *profile = &guard.profiles[i];
        profile->id = item[0];
        profile->calibration_cue=version>=GUARD_VERSION_V2?item[1]:item[0];
        profile->route_id = read_u16_le(item + 2u);
        profile->low = read_u32_le(item + 4u);
        profile->high = read_u32_le(item + 8u);
        profile->stable_ms = read_u32_le(item + 12u);
        profile->hysteresis = read_u32_le(item + 16u);
        profile->cooldown_ms=version>=GUARD_VERSION_V2?
            read_u32_le(item+20u):0u;
        profile->next_allowed=0u;
        profile->custom_count=0u;profile->custom_volume=100u;profile->custom_envelope=0u;
        profile->photocell_calibrated=false;
        profile->photocell_center=0u;
        profile->photocell_tolerance=150u;
        profile->photocell_low=0u;
        profile->photocell_high=0u;
        profile->photocell2_calibrated=false;
        profile->photocell2_center=0u;
        profile->photocell2_tolerance=150u;
        profile->photocell2_low=0u;
        profile->photocell2_high=0u;
        if(version==GUARD_VERSION_V4||version==GUARD_VERSION_V5||
           version==GUARD_VERSION_V6||version==GUARD_VERSION_V7||
           version==GUARD_VERSION_V8){
            profile->custom_count=item[24];profile->custom_volume=item[25];
            profile->custom_envelope=item[26];
            if(profile->custom_count>8u||!profile->custom_volume||profile->custom_volume>100u||
               profile->custom_envelope>3u||
               (version==GUARD_VERSION_V7?item[27]>1u:
                version==GUARD_VERSION_V8?item[27]>3u:item[27]!=0u))return false;
            profile->dual_calibrated = version==GUARD_VERSION_V6 ||
                ((version==GUARD_VERSION_V7||version==GUARD_VERSION_V8)&&
                 (item[27]&1u)!=0u);
            profile->photocell_calibrated=version==GUARD_VERSION_V8&&
                (item[27]&2u)!=0u;
            for(uint8_t tone=0;tone<8u;++tone){
                const uint8_t *raw=item+28u+(uint32_t)tone*6u;
                profile->custom_hz[tone]=(uint16_t)(raw[0]|((uint16_t)raw[1]<<8));
                profile->custom_duration_ms[tone]=(uint16_t)(raw[2]|((uint16_t)raw[3]<<8));
                profile->custom_gap_ms[tone]=(uint16_t)(raw[4]|((uint16_t)raw[5]<<8));
                if(tone<profile->custom_count&&
                   (profile->custom_hz[tone]<30u||profile->custom_hz[tone]>20000u||
                    !profile->custom_duration_ms[tone]))return false;
            }
        }
        if(version==GUARD_VERSION_V6||version==GUARD_VERSION_V7||
           version==GUARD_VERSION_V8){
            const uint8_t *axes=item+GUARD_PROFILE_SIZE_V4;
            profile->mean_center_half_tenths=read_u32_le(axes);
            profile->mean_tolerance_half_tenths=read_u32_le(axes+4u);
            profile->difference_center_tenths=read_i32_le(axes+8u);
            profile->difference_tolerance_tenths=read_u32_le(axes+12u);
            if(profile->mean_center_half_tenths>20000000u||
               !profile->mean_tolerance_half_tenths||
               profile->mean_tolerance_half_tenths>20000000u||
               profile->difference_center_tenths < -10000000||
               profile->difference_center_tenths > 10000000||
               !profile->difference_tolerance_tenths||
               profile->difference_tolerance_tenths>10000000u)
                return false;
            if(version==GUARD_VERSION_V8){
                const uint8_t *photo=axes+16u;
                profile->photocell_center=read_u16_le(photo);
                profile->photocell_tolerance=read_u16_le(photo+2u);
                if(profile->photocell_center>GUARD_PHOTOCELL_ADC_MAX||
                   !profile->photocell_tolerance||
                   profile->photocell_tolerance>GUARD_PHOTOCELL_ADC_MAX)
                    return false;
            }
        }
        if ((version==GUARD_VERSION_V1&&item[1]!=1u) ||
            profile->calibration_cue>100u ||
            (version<GUARD_VERSION_V4&&profile->calibration_cue<1u) ||
            (version==GUARD_VERSION_V4&&
             ((profile->calibration_cue==0u)!=(profile->custom_count>0u))) ||
            ((version==GUARD_VERSION_V5||version==GUARD_VERSION_V6||
              version==GUARD_VERSION_V8)&&
             profile->calibration_cue==0u&&
             !profile->custom_count) ||
            profile->id < 1u || profile->id > 9u ||
            (seen & (uint16_t)(1u << (profile->id - 1u))) ||
            profile->low > profile->high || !profile->route_id ||
            profile->cooldown_ms>3600000u ||
            (profile->id!=6u&&profile->id!=7u&&profile->id!=8u&&
             profile->id!=9u&&
             profile->cooldown_ms))
            return false;
        seen |= (uint16_t)(1u << (profile->id - 1u));
    }
    if(guard.photocell_experiment)fit_photocell_ranges(false);
    memset(guard.buzzer_cues,0,sizeof(guard.buzzer_cues));
    if(has_system_cues){
        const uint8_t *header=payload+base_size;
        if(header[0]!=GUARD_BUZZER_CUE_COUNT||header[1]||header[2]||header[3])return false;
        uint32_t cue_seen=0u;
        for(uint8_t index=0;index<GUARD_BUZZER_CUE_COUNT;++index){
            const uint8_t *item=header+4u+(uint32_t)index*GUARD_BUZZER_CUE_SIZE;
            uint8_t id=item[0];
            if(id<1u||id>GUARD_BUZZER_CUE_COUNT||(cue_seen&(1u<<(id-1u)))||
               item[1]<1u||item[1]>8u||!item[2]||item[2]>100u||item[3]>3u)return false;
            GuardBuzzerCue *cue=&guard.buzzer_cues[id-1u];
            cue->count=item[1];cue->volume=item[2];cue->envelope=item[3];
            for(uint8_t tone=0;tone<8u;++tone){
                const uint8_t *raw=item+4u+(uint32_t)tone*6u;
                cue->hz[tone]=(uint16_t)(raw[0]|((uint16_t)raw[1]<<8));
                cue->duration_ms[tone]=(uint16_t)(raw[2]|((uint16_t)raw[3]<<8));
                cue->gap_ms[tone]=(uint16_t)(raw[4]|((uint16_t)raw[5]<<8));
                if(tone<cue->count&&(cue->hz[tone]<30u||cue->hz[tone]>20000u||
                   !cue->duration_ms[tone]))return false;
            }
            cue_seen|=1u<<(id-1u);
        }
        if(cue_seen!=0x007fffffu)return false;
    }
    guard.available = seen == 0x01ffu;
    return guard.available;
}
bool guard_runtime_available(void) { return guard.available; }
static bool paired_snapshot_ready(uint32_t now,LightSensorSnapshot *snapshot) {
    if(!snapshot||!light_sensor_latest_pair(snapshot,now)||
       !snapshot->primary_valid||!snapshot->secondary_valid)return false;
    uint32_t skew=snapshot->primary_age_ms>snapshot->secondary_age_ms
        ?snapshot->primary_age_ms-snapshot->secondary_age_ms
        :snapshot->secondary_age_ms-snapshot->primary_age_ms;
    return skew<=GUARD_PAIR_MAX_AGE_SKEW_MS;
}
bool guard_runtime_dual_sensor_ready(uint32_t now) {
    LightSensorSnapshot snapshot;
    return guard.dual_sensor&&paired_snapshot_ready(now,&snapshot);
}
static bool observe_latest_light(AbvmVm *vm,uint32_t now) {
    if(guard.dual_sensor) {
        LightSensorSnapshot snapshot;
        if(!paired_snapshot_ready(now,&snapshot))return false;
        uint32_t age=snapshot.primary_age_ms>snapshot.secondary_age_ms
            ?snapshot.primary_age_ms:snapshot.secondary_age_ms;
        guard.last_good_sample_at=now-age;
        uint16_t photocell_adc=0u,photocell2_adc=0u;
        uint32_t photocell_mv=0u,photocell_age=0u;
        uint32_t photocell2_mv=0u,photocell2_age=0u;
        bool photocell_valid=guard.photocell_experiment&&
            photocell_sensor_latest(&photocell_adc,&photocell_mv,
                                    &photocell_age,now);
        bool photocell2_valid=guard.photocell_experiment&&
            photocell_sensor_latest_second(&photocell2_adc,&photocell2_mv,
                                           &photocell2_age,now);
        if(photocell_valid&&photocell2_valid) {
            uint32_t photo_skew=photocell_age>photocell2_age
                ?photocell_age-photocell2_age
                :photocell2_age-photocell_age;
            if(photo_skew>GUARD_PAIR_MAX_AGE_SKEW_MS)
                photocell_valid=photocell2_valid=false;
        }
        (void)photocell_mv;
        (void)photocell2_mv;
        guard_runtime_observe_pair_with_photocells(vm,
            snapshot.primary_lux_tenths,snapshot.secondary_lux_tenths,
            photocell_valid,photocell_adc,photocell2_valid,photocell2_adc,now);
        return true;
    }
    uint32_t lux,age;
    if(!light_sensor_latest(&lux,&age,now))return false;
    guard.last_good_sample_at=now-age;
    guard_runtime_observe(vm,lux,now);
    return true;
}
#if defined(ABVM_ALPHA_RECAL_INTERLOCK_LAB) && ABVM_ALPHA_RECAL_INTERLOCK_LAB
void guard_runtime_lab_anchor_rejected(uint8_t profile) {
    if(profile<1u||profile>GUARD_PROFILE_COUNT)return;
    guard.lab_recal_required|=(uint16_t)(1u<<(profile-1u));
    guard.lab_anchor_stop_pending=true;
}
void guard_runtime_lab_anchor_recalibrated(uint8_t profile) {
    if(profile<1u||profile>GUARD_PROFILE_COUNT)return;
    guard.lab_recal_required&=(uint16_t)~(1u<<(profile-1u));
}
#endif
#if ABVM_ALPHA_START_PREFLIGHT_LAB
/* Host-only experiment: same classifier and age rule as start, with no state
 * changes. Rechecking a sample does not prove physical scene identity. */
static bool alpha_lab_snapshot_matches(const LightSensorSnapshot *snapshot) {
    if(!snapshot || !snapshot->secondary_present ||
       snapshot->primary_age_ms>GUARD_ALPHA_INTERLOCK_MAX_AGE_MS ||
       snapshot->secondary_age_ms>GUARD_ALPHA_INTERLOCK_MAX_AGE_MS)return false;
    /* Use the Guard's lab pair decision, but retain the tighter raw-noise
     * boundary before start and first action. A known pair is not proof of
     * physical identity, particularly with uncalibrated scenes. */
    uint8_t joint=alpha_joint_known_pairs_lab(
        snapshot->primary_lux_tenths,snapshot->secondary_lux_tenths);
    if(!joint)return false;
    GuardProfile *profile=profile_by_id(joint);
    if(!profile||!profile->independent_primary.calibrated||
       !profile->independent_secondary.calibrated)return false;
    uint32_t d1=snapshot->primary_lux_tenths>
        profile->independent_primary.center?
        snapshot->primary_lux_tenths-profile->independent_primary.center:
        profile->independent_primary.center-snapshot->primary_lux_tenths;
    uint32_t d2=snapshot->secondary_lux_tenths>
        profile->independent_secondary.center?
        snapshot->secondary_lux_tenths-profile->independent_secondary.center:
        profile->independent_secondary.center-snapshot->secondary_lux_tenths;
    return d1<=profile->independent_primary.tolerance&&
           d2<=profile->independent_secondary.tolerance;
}
bool guard_runtime_alpha_lab_scene_ready(uint32_t now) {
    LightSensorSnapshot snapshot;
    return guard.available && guard.dual_sensor &&
           paired_snapshot_ready(now,&snapshot) && alpha_lab_snapshot_matches(&snapshot);
}
#endif
bool guard_runtime_start(uint32_t now) {
#if defined(ABVM_ALPHA_RECAL_INTERLOCK_LAB) && ABVM_ALPHA_RECAL_INTERLOCK_LAB
    if(guard.lab_recal_required||guard.lab_anchor_stop_pending)return false;
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
    if(alpha_anchor_recal_mask()||alpha_anchor_recovery_mask()||
       calibration_runtime_alpha_recovery_persistence_pending())return false;
#endif
#endif
    if (!guard.available) return false;
    if(guard.dual_sensor) {
        LightSensorSnapshot snapshot;
        if(!paired_snapshot_ready(now,&snapshot))return false;
#if ABVM_ALPHA_START_PREFLIGHT_LAB
        if(!alpha_lab_snapshot_matches(&snapshot))return false;
#endif
    }
#if ABVM_ALPHA_START_PREFLIGHT_LAB
    else return false;
#endif
    guard.running = true;
    guard.paused = false;
    guard.active = guard.candidate = guard.last_stable = guard.stage = 0u;
    guard.targeted_active = false;
    guard.dc_then_login_pending = false;
    guard.whisper_light_active = false;
    guard.whisper_light_route = 0u;
    guard.whisper_pending=false;
    guard.whisper_followup_pending=false;
    guard.whisper_followup_lux=0u;
    guard.candidate_since = now;
    guard.last_good_sample_at = now;
    guard.event_pending = false;
    guard.watchdog_enabled=false;
    guard.watchdog_tripped=false;
    guard.manual_game_catchup=false;
    guard.watchdog_deadline=0u;
    guard.whisper_was_active=false;
    guard.alpha_uncertain_timing=false;
    guard.alpha_uncertain_kind=0u;
    guard.stage_started_at=now;
    for(uint8_t i=0;i<GUARD_PROFILE_COUNT;++i)
        guard.profiles[i].next_allowed=0u;
    return true;
}
bool guard_runtime_start_after_restart(uint32_t now) {
    if (!guard_runtime_start(now)) return false;
    /* Startup owns the post-reboot desktop phase.  Resume at the last safe
     * ordered checkpoint so Desktop is intentionally skipped and the next
     * stable Login/DC profile advances stage 1 -> 2. */
    guard.stage = 1u;
    if(guard.watchdog_timeout_ms) {
        guard.watchdog_enabled=true;
        guard.stage_started_at=now;
        guard.watchdog_deadline=now+guard.watchdog_timeout_ms;
    }
    return true;
}
void guard_runtime_stop(void) {
    guard.running = false;
    guard.paused = false;
    guard.active = guard.candidate = guard.last_stable = 0u;
    guard.targeted_active = false;
    guard.dc_then_login_pending = false;
    guard.whisper_light_active = false;
    guard.whisper_light_route = 0u;
    guard.whisper_pending=false;
    guard.whisper_followup_pending=false;
    guard.whisper_followup_lux=0u;
    guard.watchdog_enabled=false;
    guard.watchdog_tripped=false;
    guard.manual_game_catchup=false;
    guard.watchdog_deadline=0u;
    guard.whisper_was_active=false;
}
bool guard_runtime_pause(void) {
    if (!guard.running || guard.paused) return false;
    guard.paused = true;
    return true;
}
bool guard_runtime_resume(void) {
    if (!guard.running || !guard.paused) return false;
    guard.paused = false;
    if(guard.watchdog_tripped) {
        bool loading_was_expected=guard.stage==3u;
        guard.watchdog_tripped=false;
        guard.manual_game_catchup=
            loading_was_expected;
        guard.stage_started_at=0u;
        guard.watchdog_deadline=0u;
        guard.active=guard.candidate=guard.last_stable=0u;
    }
    return true;
}
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
static bool alpha_recovery_pair_candidate(const LightSensorSnapshot *snapshot,
                                           uint8_t primary,uint8_t secondary) {
    if(!snapshot||!guard.running||guard.paused||
       guard.active<1u||guard.active>GUARD_PROFILE_COUNT)return false;
    /* The joint lab rejects asymmetric captured pairs; do not grant its
     * recovery grace window when the same dataset cannot be compared. */
    if(ABVM_ALPHA_JOINT_EXPERIMENT) {
        uint16_t a=guard_runtime_independent_calibration_mask(false);
        uint16_t b=guard_runtime_independent_calibration_mask(true);
        if(!a||a!=b)return false;
    }
    GuardProfile *profile=profile_by_id(guard.active);
    if(!profile||!profile->independent_primary.calibrated||
       !profile->independent_secondary.calibrated)return false;
    uint32_t c1=profile->independent_primary.center;
    uint32_t c2=profile->independent_secondary.center;
    uint32_t t1=profile->independent_primary.tolerance;
    uint32_t t2=profile->independent_secondary.tolerance;
    uint32_t d1=snapshot->primary_lux_tenths>c1?
        snapshot->primary_lux_tenths-c1:c1-snapshot->primary_lux_tenths;
    uint32_t d2=snapshot->secondary_lux_tenths>c2?
        snapshot->secondary_lux_tenths-c2:c2-snapshot->secondary_lux_tenths;
    return ((primary==0u||primary==guard.active)&&
            secondary==guard.active&&d1>t1&&d2<=t2)||
           ((secondary==0u||secondary==guard.active)&&
            primary==guard.active&&d2>t2&&d1<=t1);
}
#endif
/* Run before pending routes, including during DC/Targeted/Whisper, which
 * normally suppress scene classification. Bad evidence must not launch a new
 * route. A fresh pair is required at the end of the debounce window. */
static bool alpha_sensor_interlock(AbvmVm *vm,uint32_t now) {
    if(!ABVM_ALPHA_MODE||!guard.dual_sensor||vm->status!=ABVM_STATUS_RUNNING) {
        guard.alpha_uncertain_timing=false;
        return false;
    }
    LightSensorSnapshot snapshot;
    if(!paired_snapshot_ready(now,&snapshot)) {
        guard.alpha_uncertain_timing=false;
        return false; /* existing sensor-pair timeout handles missing data */
    }
    uint32_t age=snapshot.primary_age_ms>snapshot.secondary_age_ms?
        snapshot.primary_age_ms:snapshot.secondary_age_ms;
    guard.last_good_sample_at=now-age;
    uint8_t a=alpha_unique(independent_axis_mask(false,snapshot.primary_lux_tenths));
    uint8_t b=alpha_unique(independent_axis_mask(true,snapshot.secondary_lux_tenths));
    uint8_t kind=(!a&&!b)?1u:((a&&b&&a!=b)?2u:0u);
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
    bool recoverable=alpha_recovery_pair_candidate(&snapshot,a,b);
#else
    bool recoverable=false;
#endif
    if(ABVM_ALPHA_JOINT_EXPERIMENT) {
        uint8_t joint=alpha_joint_known_pairs_lab(
            snapshot.primary_lux_tenths,snapshot.secondary_lux_tenths);
        kind=joint?0u:(recoverable?4u:3u);
    }
    if(!kind) { guard.alpha_uncertain_timing=false; return false; }
    if(kind==4u) {
        if(!guard.alpha_uncertain_timing||guard.alpha_uncertain_kind!=kind) {
            guard.alpha_uncertain_timing=true;
            guard.alpha_uncertain_kind=kind;
            guard.alpha_uncertain_since=now;
            return true;
        }
        if(!reached(now,guard.alpha_uncertain_since+5000u))return true;
        guard.last_pair_valid=true;
        guard.last_lux1_tenths=snapshot.primary_lux_tenths;
        guard.last_lux2_tenths=snapshot.secondary_lux_tenths;
        guard.last_difference_tenths=(int32_t)(
            (int64_t)snapshot.secondary_lux_tenths-
            (int64_t)snapshot.primary_lux_tenths);
        guard.running=false;
        abvm_stop(vm,now);
        emit(GUARD_EVENT_SENSOR_INTERLOCK,guard.active,0u,0u,0u,
             "recovery-window-expired");
        return true;
    }
    if(!guard.alpha_uncertain_timing||guard.alpha_uncertain_kind!=kind) {
        guard.alpha_uncertain_timing=true;
        guard.alpha_uncertain_kind=kind;
        guard.alpha_uncertain_since=now;
    } else if(reached(now,guard.alpha_uncertain_since+GUARD_ALPHA_UNCERTAIN_MS)&&
              snapshot.primary_age_ms<=GUARD_ALPHA_INTERLOCK_MAX_AGE_MS&&
              snapshot.secondary_age_ms<=GUARD_ALPHA_INTERLOCK_MAX_AGE_MS) {
        guard.last_pair_valid=true;
        guard.last_lux1_tenths=snapshot.primary_lux_tenths;
        guard.last_lux2_tenths=snapshot.secondary_lux_tenths;
        guard.last_difference_tenths=(int32_t)((int64_t)snapshot.secondary_lux_tenths-
                                                (int64_t)snapshot.primary_lux_tenths);
        guard.running=false;
        abvm_stop(vm,now);
        emit(GUARD_EVENT_SENSOR_INTERLOCK,guard.active,0u,0u,0u,
             kind==1u?"both-sensors-unclear":
             (kind==2u?"sensor-profile-conflict":"joint-sensors-unclear"));
    }
    return true;
}
#if defined(ABVM_ALPHA_RECAL_INTERLOCK_LAB) && ABVM_ALPHA_RECAL_INTERLOCK_LAB
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
/* Retry only after stopping; a failed write must not release the RAM latch.
 * This cannot persist anything if power disappears before a successful write. */
static void lab_anchor_persist_service(uint32_t now) {
    uint16_t missing=(uint16_t)(guard.lab_recal_required & ~alpha_anchor_recal_mask());
    if(!missing)return;
    if(guard.lab_recal_write_attempted &&
       !reached(now,guard.lab_recal_last_write_at+5000u))return;
    guard.lab_recal_write_attempted=true;
    guard.lab_recal_last_write_at=now;
    for(uint8_t id=1u;id<=GUARD_PROFILE_COUNT;++id)
        if(missing&(1u<<(id-1u))) {
            (void)alpha_anchor_recal_require(id);
            return;
        }
}
#endif
static bool lab_anchor_fault_service(AbvmVm *vm,uint32_t now) {
    if(!vm||!guard.lab_anchor_stop_pending)return false;
    guard.lab_anchor_stop_pending=false;
    guard.running=false;
    abvm_stop(vm,now);
    emit(GUARD_EVENT_SENSOR_INTERLOCK,guard.active,0u,0u,0u,"anchor-recalibration-required");
    return true;
}
#endif
void guard_runtime_service(AbvmVm *vm, uint32_t now) {
#if defined(ABVM_ALPHA_RECAL_INTERLOCK_LAB) && ABVM_ALPHA_RECAL_INTERLOCK_LAB
    if(lab_anchor_fault_service(vm,now)) {
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
        lab_anchor_persist_service(now);
#endif
        return;
    }
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
    lab_anchor_persist_service(now);
#endif
#endif
    if (!vm || vm->status == ABVM_STATUS_PAUSED) return;
    /* Cycle-owned routes can run while the normal Guard state is stopped.
     * Sensor interlock must still supervise those routes. */
    if(alpha_sensor_interlock(vm,now))return;
    if (!guard.running || guard.paused) return;
    if(guard.watchdog_enabled) {
        if(!guard.watchdog_deadline) {
            guard.stage_started_at=now;
            guard.watchdog_deadline=now+guard.watchdog_timeout_ms;
        } else if(reached(now,guard.watchdog_deadline)) {
            trip_operator_watchdog(vm,now,expected_profile(),
                                   "expected-stage-timeout");
            return;
        }
    }
    if(guard.whisper_pending) {
        if(vm->route_id==GUARD_ROUTE_RESTART||
           vm->route_id==GUARD_ROUTE_STARTUP||
           vm->status!=ABVM_STATUS_RUNNING) {
            guard.whisper_pending=false;
            guard.whisper_pending_replaces_targeted=false;
            return;
        }
        if(guard.input_locked)return;
        bool replace_targeted =
            guard.whisper_pending_replaces_targeted &&
            guard.targeted_active && targeted_route_active(vm);
        int started=replace_targeted
            ? abvm_replace_interrupt_route(vm,guard.whisper_pending_route,now)
            : abvm_interrupt_route(vm,guard.whisper_pending_route,now);
        if(!started) {
            fault(vm,now,"whisper-deferred-interrupt-failed");
            return;
        }
        if(replace_targeted)guard.targeted_active=false;
        guard.whisper_light_active=true;
        guard.whisper_light_route=guard.whisper_pending_route;
        arm_light_whisper_cooldown(guard.whisper_pending_profile,now);
        guard.whisper_was_active=true;
        emit(GUARD_EVENT_ROUTE,guard.whisper_pending_profile,
             guard.whisper_pending_route,4u,guard.whisper_pending_lux,
             guard.whisper_pending_profile==8u?
             "deferred-whisper-repeat-after-input-release":
             "deferred-whisper-new-after-input-release");
        guard.whisper_pending=false;
        guard.whisper_pending_replaces_targeted=false;
        return;
    }
    /*
     * Targeted is an interrupt-and-resume macro. Its optical lock ends only
     * after the VM has restored the suspended route; seeing Game light while
     * the macro is still running is not completion.
     */
    if(guard.targeted_active&&!targeted_route_active(vm)) {
        guard.targeted_active=false;
        guard.active=guard.candidate=guard.last_stable=0u;
    }
    /*
     * Whisper New/Repeat describe transient overlays, not a durable optical
     * scene.  While either bounded interrupt is running, ignore every Guard
     * sample (including an apparent Desktop return) and let every Whisper
     * step finish.  This applies equally to light-, sound-, and manual-origin
     * interrupts.  The current sensor state is evaluated again only after the
     * VM restores the suspended route.
     */
    if (whisper_route_active(vm)) {
        guard.whisper_was_active=true;
        if(!observe_latest_light(vm,now)&&
           reached(now,guard.last_good_sample_at+guard.sensor_timeout_ms))
            fault(vm,now,guard.dual_sensor?
                  "sensor-pair-timeout":"sensor-timeout");
        return;
    }
    if(guard.whisper_was_active) {
        if(guard.whisper_followup_pending) {
            if(vm->status==ABVM_STATUS_RUNNING&&
               vm->route_id!=GUARD_ROUTE_RESTART&&
               vm->route_id!=GUARD_ROUTE_STARTUP) {
                if(guard.input_locked) {
                    guard.whisper_pending=true;
                    guard.whisper_pending_replaces_targeted=false;
                    guard.whisper_pending_profile=8u;
                    guard.whisper_pending_route=GUARD_ROUTE_WHISPER_REPEAT;
                    guard.whisper_pending_lux=guard.whisper_followup_lux;
                    guard.whisper_followup_pending=false;
                    return;
                }
                if(!abvm_interrupt_route(vm,GUARD_ROUTE_WHISPER_REPEAT,now)) {
                    fault(vm,now,"whisper-followup-interrupt-failed");
                    return;
                }
                guard.whisper_followup_pending=false;
                guard.whisper_light_active=true;
                guard.whisper_light_route=GUARD_ROUTE_WHISPER_REPEAT;
                arm_light_whisper_cooldown(8u,now);
                guard.whisper_was_active=true;
                emit(GUARD_EVENT_ROUTE,8u,GUARD_ROUTE_WHISPER_REPEAT,4u,
                     guard.whisper_followup_lux,
                     "queued-whisper-repeat-after-whisper-new");
                return;
            }
            guard.whisper_followup_pending=false;
        }
        guard.whisper_was_active=false;
    }
    if (guard.whisper_light_active) {
        guard.whisper_light_active = false;
    }
    if(!observe_latest_light(vm,now)&&
       reached(now,guard.last_good_sample_at+guard.sensor_timeout_ms))
        fault(vm,now,guard.dual_sensor?
              "sensor-pair-timeout":"sensor-timeout");
}
void guard_runtime_set_input_locked(bool locked){guard.input_locked=locked;}
static void observe_common(AbvmVm *vm,uint32_t lux,uint32_t lux1_tenths,
                           uint32_t lux2_tenths,bool dual,
                           bool photocell1_valid,uint16_t photocell1_adc,
                           bool photocell2_valid,uint16_t photocell2_adc,
                           uint32_t now) {
    if (!guard.running || !vm) return;
    if(dual!=guard.dual_sensor) {
        guard.candidate=0u;
        return;
    }
    /* DC is a required recovery macro.  Do not let a fast Dashboard/Login
     * light change abort it before its completion event can chain Login/DC. */
    if (guard.dc_then_login_pending && vm->status == ABVM_STATUS_RUNNING &&
        vm->route_id == GUARD_ROUTE_DC) return;
    if(guard.targeted_active&&targeted_route_active(vm)) {
        /*
         * Targeted New/Repeat are bounded macros, not durable scenes. Ignore
         * Game, Desktop, the other Targeted range and unknown light until every
         * Targeted step has finished. Stable Login/DC keeps absolute priority.
         * Stable optical Whisper New/Repeat can safely replace Targeted while
         * preserving the exact suspended Game cursor.
         */
        uint8_t targeted_matches=0u;
        GuardProfile *targeted_match=dual
            ?unique_pair_or_photocell_match(lux,lux1_tenths,lux2_tenths,
                photocell1_valid,photocell1_adc,photocell2_valid,
                photocell2_adc,&targeted_matches)
            :unique_match(lux,lux1_tenths,lux2_tenths,dual,&targeted_matches);
        if(targeted_matches!=1u||!targeted_match||
           (targeted_match->id!=2u&&targeted_match->id!=7u&&
            targeted_match->id!=8u)) {
            if(guard.candidate==2u||guard.candidate==7u||
               guard.candidate==8u)
                guard.candidate=0u;
            return;
        }
        uint8_t priority_profile=targeted_match->id;
        if(priority_profile==8u&&cooldown_active(targeted_match,now)) {
            if(guard.candidate==8u)guard.candidate=0u;
            return;
        }
        if(guard.active==priority_profile) {
            guard.candidate=0u;
            return;
        }
        if(guard.candidate!=priority_profile) {
            guard.candidate=priority_profile;
            guard.candidate_since=now;
            emit(GUARD_EVENT_STATE,priority_profile,0u,
                 priority_profile==2u?0u:4u,lux,
                 priority_profile==2u?
                 "dc-candidate-during-targeted":
                 priority_profile==8u?
                 "whisper-repeat-candidate-during-targeted":
                 "whisper-new-candidate-during-targeted");
            return;
        }
        if(!reached(now,guard.candidate_since+
                    targeted_match->stable_ms))return;
        guard.active=priority_profile;
        guard.candidate=0u;
        if(priority_profile==2u) {
            transition(vm,2u,lux,now);
            return;
        }
        if(guard.input_locked) {
            guard.whisper_pending=true;
            guard.whisper_pending_replaces_targeted=true;
            guard.whisper_pending_profile=priority_profile;
            guard.whisper_pending_route=priority_profile==8u?
                GUARD_ROUTE_WHISPER_REPEAT:GUARD_ROUTE_WHISPER;
            guard.whisper_pending_lux=lux;
            emit(GUARD_EVENT_STATE,priority_profile,0u,4u,lux,
                 priority_profile==8u?
                 "whisper-repeat-waiting-input-release-during-targeted":
                 "whisper-new-waiting-input-release-during-targeted");
            return;
        }
        uint16_t whisper_route=priority_profile==8u?
            GUARD_ROUTE_WHISPER_REPEAT:GUARD_ROUTE_WHISPER;
        if(!abvm_replace_interrupt_route(vm,whisper_route,now)) {
            fault(vm,now,"targeted-to-whisper-replace-failed");
            return;
        }
        guard.targeted_active=false;
        guard.whisper_light_active=true;
        guard.whisper_light_route=whisper_route;
        arm_light_whisper_cooldown(priority_profile,now);
        guard.whisper_was_active=true;
        emit(GUARD_EVENT_ROUTE,priority_profile,whisper_route,4u,lux,
             priority_profile==8u?
             "targeted-cancelled-to-whisper-repeat-light-interrupt":
             "targeted-cancelled-to-whisper-new-light-interrupt");
        return;
    }
    if (whisper_route_active(vm)) {
        guard.whisper_was_active=true;
        /*
         * A stable Login/DC scene is the sole exception to Whisper's optical
         * lock: recovery must replace the transient overlay immediately.
         * Desktop and every other scene remain ignored until Whisper ends.
         */
        uint8_t whisper_matches = 0u;
        GuardProfile *whisper_match = dual
            ?unique_pair_or_photocell_match(lux,lux1_tenths,lux2_tenths,
                photocell1_valid,photocell1_adc,photocell2_valid,
                photocell2_adc,&whisper_matches)
            :unique_match(lux,lux1_tenths,lux2_tenths,dual,&whisper_matches);
        bool repeat_during_new=vm->route_id==GUARD_ROUTE_WHISPER&&
            whisper_matches==1u&&whisper_match&&whisper_match->id==8u;
        if(repeat_during_new&&!guard.whisper_followup_pending) {
            if(cooldown_active(whisper_match,now)) {
                if(guard.candidate==8u)guard.candidate=0u;
                return;
            }
            if(guard.candidate!=8u) {
                guard.candidate=8u;
                guard.candidate_since=now;
                emit(GUARD_EVENT_STATE,8u,0u,4u,lux,
                     "whisper-repeat-candidate-during-whisper-new");
                return;
            }
            if(!reached(now,guard.candidate_since+whisper_match->stable_ms))
                return;
            guard.active=8u;
            guard.candidate=0u;
            guard.whisper_followup_pending=true;
            guard.whisper_followup_lux=lux;
            emit(GUARD_EVENT_STATE,8u,GUARD_ROUTE_WHISPER_REPEAT,4u,lux,
                 "whisper-repeat-queued-after-whisper-new");
            return;
        }
        if (whisper_matches != 1u || !whisper_match ||
            whisper_match->id != 2u) {
            if (guard.candidate == 2u || guard.candidate==8u)
                guard.candidate = 0u;
            return;
        }
        if (guard.active == 2u) {
            guard.candidate = 0u;
            return;
        }
        if (guard.candidate != 2u) {
            guard.candidate = 2u;
            guard.candidate_since = now;
            emit(GUARD_EVENT_STATE, 2u, 0u, 0u, lux,
                 "dc-candidate-during-whisper");
            return;
        }
        if (!reached(now, guard.candidate_since +
                     whisper_match->stable_ms)) return;
        guard.active = 2u;
        guard.candidate = 0u;
        transition(vm, 2u, lux, now);
        return;
    }
    if (guard.whisper_light_active) {
        guard.whisper_light_active = false;
    }
    GuardProfile *active = profile_by_id(guard.active);
    uint8_t matches = 0u;
    GuardProfile *match = dual
        ?unique_pair_or_photocell_match(lux,lux1_tenths,lux2_tenths,
            photocell1_valid,photocell1_adc,photocell2_valid,
            photocell2_adc,&matches)
        :unique_match(lux,lux1_tenths,lux2_tenths,false,&matches);
    if (matches != 1u) {
        if (active && inside(active,lux,lux1_tenths,lux2_tenths,
                             dual,true)) {
            guard.candidate = 0u;
            return;
        }
    }
    if (matches != 1u) {
        bool changed = guard.active || guard.candidate;
        guard.active = guard.candidate = guard.last_stable = 0u;
        if (changed) emit(GUARD_EVENT_STATE, 0u, 0u, 0u, lux,
                          matches ? "ambiguous" : "unknown");
        return;
    }
    if (guard.active == match->id) {
        guard.candidate = 0u;
        return;
    }
    if (guard.candidate != match->id) {
        guard.candidate = match->id;
        guard.candidate_since = now;
        emit(GUARD_EVENT_STATE, match->id, 0u, 0u, lux, "candidate");
        return;
    }
    if (!reached(now, guard.candidate_since + match->stable_ms)) return;
    guard.active = match->id;
    guard.candidate = 0u;
    transition(vm, match->id, lux, now);
}
void guard_runtime_observe(AbvmVm *vm,uint32_t lux_tenths,uint32_t now) {
    guard.last_pair_valid=false;
    observe_common(vm,lux_tenths,0u,0u,false,false,0u,false,0u,now);
}
void guard_runtime_observe_pair(AbvmVm *vm,uint32_t lux1_tenths,
                                uint32_t lux2_tenths,uint32_t now) {
    guard_runtime_observe_pair_with_photocells(vm,lux1_tenths,lux2_tenths,
                                                false,0u,false,0u,now);
}
void guard_runtime_observe_pair_with_photocell(AbvmVm *vm,
    uint32_t lux1_tenths,uint32_t lux2_tenths,bool photocell_valid,
    uint16_t photocell_adc,uint32_t now) {
    /* Preserve source compatibility, but do not adjudicate from one LDR alone. */
    guard_runtime_observe_pair_with_photocells(vm,lux1_tenths,lux2_tenths,
        photocell_valid,photocell_adc,false,0u,now);
}
void guard_runtime_observe_pair_with_photocells(AbvmVm *vm,
    uint32_t lux1_tenths,uint32_t lux2_tenths,
    bool photocell1_valid,uint16_t photocell1_adc,
    bool photocell2_valid,uint16_t photocell2_adc,uint32_t now) {
    uint32_t mean_tenths=(uint32_t)(((uint64_t)lux1_tenths+
                                     lux2_tenths+1u)/2u);
    guard.last_pair_valid=true;
    guard.last_lux1_tenths=lux1_tenths;
    guard.last_lux2_tenths=lux2_tenths;
    guard.last_difference_tenths=(int32_t)((int64_t)lux2_tenths-
                                           (int64_t)lux1_tenths);
    observe_common(vm,mean_tenths,lux1_tenths,lux2_tenths,true,
                    photocell1_valid,photocell1_adc,
                    photocell2_valid,photocell2_adc,now);
}
bool guard_runtime_route_complete(AbvmVm *vm,uint16_t route_id,
                                  uint32_t now) {
    if(!guard.running||!guard.dc_then_login_pending||
       route_id!=GUARD_ROUTE_DC||!vm)return false;
    guard.dc_then_login_pending=false;
    GuardProfile *login=profile_by_id(2u);
    if(!login){fault(vm,now,"login-or-dc-profile-missing");return true;}
    /* Keep stage 2 and the stable Login/DC optical latch.  The next stable
     * Dashboard sample will continue the normal 2 -> 3 -> 4 -> 5 order. */
    execute(vm,2u,login->route_id,1u,0u,now,
            "dc-complete-to-login-or-dc");
    return true;
}
bool guard_runtime_take_event(GuardRuntimeEvent *event) {
    if (!guard.event_pending || !event) return false;
    *event = guard.pending;
    guard.event_pending = false;
    return true;
}
bool guard_runtime_running(void) { return guard.running; }
bool guard_runtime_paused(void) { return guard.paused; }
bool guard_runtime_watchdog_tripped(void) { return guard.watchdog_tripped; }
uint8_t guard_runtime_active_profile(void) { return guard.active; }
uint8_t guard_runtime_stage(void) { return guard.stage; }
uint8_t guard_runtime_expected_profile(void) { return expected_profile(); }
uint32_t guard_runtime_stage_elapsed(uint32_t now) {
    return guard.watchdog_enabled?now-guard.stage_started_at:0u;
}
uint32_t guard_runtime_watchdog_timeout_ms(void) {
    return guard.watchdog_timeout_ms;
}
uint8_t guard_runtime_calibration_cue(uint8_t profile_id) {
    GuardProfile *profile=profile_by_id(profile_id);
    return profile?profile->calibration_cue:profile_id;
}
bool guard_runtime_calibration_pattern(uint8_t profile_id,uint16_t hz[8],
    uint16_t duration_ms[8],uint16_t gap_ms[8],uint8_t *count,
    uint8_t *volume,uint8_t *envelope){
    GuardProfile *profile=profile_by_id(profile_id);
    if(!profile||!profile->custom_count)return false;
    for(uint8_t i=0;i<profile->custom_count;++i){
        hz[i]=profile->custom_hz[i];duration_ms[i]=profile->custom_duration_ms[i];
        gap_ms[i]=profile->custom_gap_ms[i];
    }
    *count=profile->custom_count;*volume=profile->custom_volume;*envelope=profile->custom_envelope;
    return true;
}
bool guard_runtime_calibration_style(uint8_t profile_id,uint8_t *volume,
                                     uint8_t *envelope){
    GuardProfile *profile=profile_by_id(profile_id);
    if(!profile)return false;
    *volume=profile->custom_volume;*envelope=profile->custom_envelope;
    return true;
}
bool guard_runtime_buzzer_cue(uint8_t cue_id,uint16_t hz[8],
    uint16_t duration_ms[8],uint16_t gap_ms[8],uint8_t *count,
    uint8_t *volume,uint8_t *envelope){
    if(cue_id<1u||cue_id>GUARD_BUZZER_CUE_COUNT)return false;
    GuardBuzzerCue *cue=&guard.buzzer_cues[cue_id-1u];
    if(!cue->count)return false;
    for(uint8_t i=0;i<cue->count;++i){
        hz[i]=cue->hz[i];duration_ms[i]=cue->duration_ms[i];gap_ms[i]=cue->gap_ms[i];
    }
    *count=cue->count;*volume=cue->volume;*envelope=cue->envelope;
    return true;
}
const char *guard_runtime_profile_name(uint8_t profile_id) {
    static const char *names[] = {
        "unknown", "desktop", "login-or-dc", "character-dashboard",
        "entering-game-loading", "game", "targeted", "whisper-new",
        "whisper-repeat", "targeted-repeat"
    };
    return profile_id <= 9u ? names[profile_id] : "invalid";
}

bool guard_runtime_get_profile_range(uint8_t profile_id,uint32_t *low_tenths,
                                     uint32_t *high_tenths) {
    GuardProfile *profile=profile_by_id(profile_id);
    if(guard.dual_sensor||!profile||!low_tenths||!high_tenths)return false;
    *low_tenths=profile->low;*high_tenths=profile->high;return true;
}

bool guard_runtime_set_profile_range(uint8_t profile_id,uint32_t low_tenths,uint32_t high_tenths) {
    GuardProfile *profile=profile_by_id(profile_id);
    if(guard.dual_sensor||!profile||low_tenths>high_tenths||high_tenths>1000000u)return false;
    profile->low=low_tenths;profile->high=high_tenths;return true;
}

