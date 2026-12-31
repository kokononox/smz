#include "guard_runtime.h"

#include <string.h>
#include "light_sensor.h"
#include "photocell_sensor.h"
#include "optical_epoch.h"

#define GUARD_VERSION_V1 1u
#define GUARD_VERSION_V2 2u
#define GUARD_VERSION_V3 3u
#define GUARD_VERSION_V4 4u
#define GUARD_VERSION_V5 5u
#define GUARD_VERSION_V6 6u
#define GUARD_VERSION_V7 7u
#define GUARD_VERSION_V8 8u
#define GUARD_VERSION_V9 9u
#define GUARD_VERSION_V10 10u
#define GUARD_VERSION_V11 11u
#define GUARD_PROFILE_COUNT 9u
#define GUARD_PROFILE_SIZE_V1 20u
#define GUARD_PROFILE_SIZE_V2 24u
#define GUARD_PROFILE_SIZE_V4 76u
#define GUARD_PROFILE_SIZE_V6 92u
#define GUARD_PROFILE_SIZE_V8 96u
#define GUARD_PROFILE_SIZE_V9 104u
#define GUARD_PHOTOCELL_POLICY_SIZE 4u
#define GUARD_LIGHT_TRIGGER_FLAGS_SIZE 1u
#define GUARD_LIGHT_TRIGGER_ALL 0x0fu
#define GUARD_PHOTOCELL_ADC_MAX 4095u
#define GUARD_PHOTOCELL_CONFIRM_SAMPLES 8u
#define GUARD_LIGHT_RANGE_TRIP_SAMPLES 3u
#define GUARD_LIGHT_RANGE_CAL_SAMPLES 12u
#define GUARD_LIGHT_RANGE_VERIFY_SAMPLES 8u
#define GUARD_BUZZER_CUE_COUNT 23u
#define GUARD_BUZZER_CUE_SIZE 52u
#define GUARD_PAIR_MAX_AGE_SKEW_MS 250u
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
    uint16_t photocell3_center;
    uint16_t photocell3_tolerance;
    uint16_t photocell3_low;
    uint16_t photocell3_high;
    bool photocell3_calibrated;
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
    bool triple_photocell_descriptor;
    bool photocell_disconnect_policy;
    bool light_trigger_overrides;
    bool photocell_tripped;
    bool light_range_recovery;
    bool light_range_recovery_ready;
    bool light_range_overlay_valid;
    bool light_range_trip_sample_seen;
    bool light_range_sample_seen;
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
    uint16_t photocell_disconnect_threshold;
    uint8_t photocell_disconnect_confirm_samples;
    uint8_t photocell_disconnect_below[3];
    uint8_t light_trigger_flags;
    uint8_t photocell_disconnect_above[3];
    uint32_t photocell_last_sample_at[3];
    bool photocell_sample_seen[3];
    uint8_t photocell_recovered_mask;
    uint8_t photocell_trip_channel;
    uint16_t photocell_trip_adc;
    uint8_t light_range_profile;
    uint8_t light_range_trip_samples;
    uint8_t light_range_cal_samples;
    uint8_t light_range_anchor_mask;
    uint8_t light_range_verify_samples;
    uint32_t light_range_trip_last_sample_at;
    uint32_t light_range_last_sample_at;
    uint32_t light_range_overlay_mean_center;
    int32_t light_range_overlay_difference_center;
    uint32_t light_range_seed_mean;
    int32_t light_range_seed_difference;
    uint64_t light_range_mean_sum;
    int64_t light_range_difference_sum;
    uint32_t candidate_since;
    uint32_t last_good_sample_at;
    uint32_t watchdog_timeout_ms;
    uint32_t stage_started_at;
    uint32_t watchdog_deadline;
    bool watchdog_enabled;
    bool watchdog_tripped;
    bool startup_unknown_tracking;
    uint32_t startup_unknown_since;
    uint32_t startup_unknown_last_sample;
    uint8_t missing_calibration_profile;
    bool manual_game_catchup;
    bool whisper_was_active;
    bool last_pair_valid;
    uint32_t last_lux1_tenths;
    uint32_t last_lux2_tenths;
    int32_t last_difference_tenths;
    GuardProfile profiles[GUARD_PROFILE_COUNT];
    GuardBuzzerCue buzzer_cues[GUARD_BUZZER_CUE_COUNT];
    GuardRuntimeEvent pending;
    bool event_pending;
} GuardState;

static GuardState guard;
/* Program snapshots are separate from mutable bank calibration. They are
 * invalidated before every init, including failed loads. They do not prove
 * that stored centers are eligible for a tolerance fallback. */
static GuardBankCalibration program_calibration;
static GuardProgramTolerances program_tolerances[GUARD_PROFILE_COUNT];
static bool program_tolerances_valid;
static uint8_t program_binding[32];
static bool program_binding_valid;
bool guard_runtime_program_binding(uint8_t out[32]) {
    if (!out || !program_tolerances_valid || !program_binding_valid) return false;
    memcpy(out, program_binding, sizeof(program_binding));
    return true;
}
bool guard_runtime_program_tolerances(uint8_t profile_id,
                                      GuardProgramTolerances *out) {
    if (!out || !program_tolerances_valid || profile_id < 1u ||
        profile_id > GUARD_PROFILE_COUNT) return false;
    *out = program_tolerances[profile_id - 1u];
    return true;
}
bool guard_runtime_program_calibration(GuardBankCalibration *out) {
    if (!out || !program_tolerances_valid) return false;
    *out = program_calibration;
    return true;
}
/* Kept outside GuardState so init cannot reuse a live context token. */
static OpticalEpoch guard_calibration_epoch;
bool guard_runtime_calibration_epoch(uint32_t *out) {
    return guard.available && optical_epoch_get(&guard_calibration_epoch,out);
}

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
static void monitor_photocell_connection(AbvmVm *vm,uint32_t now);
static void observe_pair_triple_at(
    AbvmVm *vm,uint32_t lux1_tenths,uint32_t lux2_tenths,
    bool photocell1_valid,uint16_t photocell1_adc,
    bool photocell2_valid,uint16_t photocell2_adc,
    bool photocell3_valid,uint16_t photocell3_adc,
    uint32_t now,uint32_t sample_at);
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
static bool cooldown_active(const GuardProfile *profile,uint32_t now) {
    return profile&&profile->cooldown_ms&&profile->next_allowed&&
           !reached(now,profile->next_allowed);
}
static bool light_trigger_enabled(uint8_t profile_id) {
    uint8_t flag = profile_id == 6u ? 0x01u :
                   profile_id == 9u ? 0x02u :
                   profile_id == 7u ? 0x04u :
                   profile_id == 8u ? 0x08u : 0u;
    return !flag || !guard.light_trigger_overrides ||
           (guard.light_trigger_flags & flag) != 0u;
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
    if (!profile->dual_calibrated) return false;
    uint64_t mean = (uint64_t)lux1_tenths + lux2_tenths;
    int64_t difference = (int64_t)lux2_tenths - (int64_t)lux1_tenths;
    uint32_t mean_center = profile->mean_center_half_tenths;
    int32_t difference_center = profile->difference_center_tenths;
    if (guard.light_range_overlay_valid &&
        guard.light_range_profile == profile->id) {
        mean_center = guard.light_range_overlay_mean_center;
        difference_center = guard.light_range_overlay_difference_center;
    }
    int64_t mean_delta = (int64_t)mean - mean_center;
    int64_t difference_delta = difference - difference_center;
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
static void fit_photocell_ranges(uint8_t channel) {
    if(channel>2u)return;
    uint8_t order[GUARD_PROFILE_COUNT];
    uint8_t count=0u;
    for(uint8_t i=0u;i<GUARD_PROFILE_COUNT;++i) {
        GuardProfile *profile=&guard.profiles[i];
        bool *calibrated=channel==1u?&profile->photocell2_calibrated:
            channel==2u?&profile->photocell3_calibrated:
                        &profile->photocell_calibrated;
        uint16_t center=channel==1u?profile->photocell2_center:
            channel==2u?profile->photocell3_center:profile->photocell_center;
        uint16_t tolerance=channel==1u?profile->photocell2_tolerance:
            channel==2u?profile->photocell3_tolerance:profile->photocell_tolerance;
        if(!*calibrated)continue;
        uint32_t low=center>tolerance?(uint32_t)center-tolerance:0u;
        uint32_t high=(uint32_t)center+tolerance;
        if(high>GUARD_PHOTOCELL_ADC_MAX)high=GUARD_PHOTOCELL_ADC_MAX;
        uint16_t *profile_low=channel==1u?&profile->photocell2_low:
            channel==2u?&profile->photocell3_low:&profile->photocell_low;
        uint16_t *profile_high=channel==1u?&profile->photocell2_high:
            channel==2u?&profile->photocell3_high:&profile->photocell_high;
        *profile_low=(uint16_t)low;
        *profile_high=(uint16_t)high;
        uint8_t at=count;
        while(at>0u) {
            GuardProfile *previous=&guard.profiles[order[at-1u]];
            uint16_t previous_center=channel==1u?previous->photocell2_center:
                channel==2u?previous->photocell3_center:previous->photocell_center;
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
        uint16_t left_center=channel==1u?left->photocell2_center:
            channel==2u?left->photocell3_center:left->photocell_center;
        uint16_t right_center=channel==1u?right->photocell2_center:
            channel==2u?right->photocell3_center:right->photocell_center;
        uint16_t left_high=channel==1u?left->photocell2_high:
            channel==2u?left->photocell3_high:left->photocell_high;
        uint16_t right_low=channel==1u?right->photocell2_low:
            channel==2u?right->photocell3_low:right->photocell_low;
        if(left_center==right_center||left_high<right_low)continue;
        uint32_t middle=((uint32_t)left_center+right_center)/2u;
        if(middle<right_low)middle=right_low;
        if(middle>left_high)middle=left_high;
        uint16_t *left_high_bound=channel==1u?&left->photocell2_high:
            channel==2u?&left->photocell3_high:&left->photocell_high;
        uint16_t *right_low_bound=channel==1u?&right->photocell2_low:
            channel==2u?&right->photocell3_low:&right->photocell_low;
        *left_high_bound=(uint16_t)middle;
        *right_low_bound=(uint16_t)(middle+1u);
    }
}
static GuardProfile *unique_dual_photocell_match(
    uint16_t adc1,uint16_t adc2,uint16_t candidates,
    uint8_t *matches_out) {
    GuardProfile *match=NULL;
    uint8_t matches=0u;
    /* The three-channel descriptor is parse-only until the 2-of-3 adjudicator
     * lands. Never silently reduce it to the older two-channel policy. */
    if(guard.triple_photocell_descriptor) {
        if(matches_out)*matches_out=0u;
        return NULL;
    }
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
static GuardProfile *unique_triple_photocell_majority(
    const uint16_t adc[3],const bool valid[3],uint16_t candidates,
    uint8_t *matches_out) {
    uint8_t votes[GUARD_PROFILE_COUNT]={0u};
    if(!adc||!valid||!candidates) {
        if(matches_out)*matches_out=candidate_count(candidates);
        return NULL;
    }
    for(uint8_t channel=0u;channel<3u;++channel) {
        if(!valid[channel])continue;
        bool complete=true;
        uint8_t channel_matches=0u,matched_index=0u;
        for(uint8_t i=0u;i<GUARD_PROFILE_COUNT;++i) {
            const uint16_t bit=(uint16_t)(1u<<i);
            if(!(candidates&bit))continue;
            GuardProfile *profile=&guard.profiles[i];
            bool calibrated=channel==0u?profile->photocell_calibrated:
                channel==1u?profile->photocell2_calibrated:
                            profile->photocell3_calibrated;
            if(!calibrated) {
                complete=false;
                break;
            }
            uint16_t low=channel==0u?profile->photocell_low:
                channel==1u?profile->photocell2_low:profile->photocell3_low;
            uint16_t high=channel==0u?profile->photocell_high:
                channel==1u?profile->photocell2_high:profile->photocell3_high;
            if(adc[channel]>=low&&adc[channel]<=high) {
                matched_index=i;
                ++channel_matches;
            }
        }
        if(complete&&channel_matches==1u)
            ++votes[matched_index];
    }
    GuardProfile *majority=NULL;
    uint8_t majority_count=0u;
    for(uint8_t i=0u;i<GUARD_PROFILE_COUNT;++i)
        if(votes[i]>=2u) {
            majority=&guard.profiles[i];
            ++majority_count;
        }
    if(matches_out)*matches_out=majority_count==1u?1u:
        candidate_count(candidates);
    return majority_count==1u?majority:NULL;
}
bool guard_runtime_photocell_candidate_calibration_gap(
    uint32_t lux1_tenths,uint32_t lux2_tenths,
    uint16_t *candidate_mask,uint8_t *incomplete_channels) {
    if(candidate_mask)*candidate_mask=0u;
    if(incomplete_channels)*incomplete_channels=0u;
    if(!guard.dual_sensor||!guard.photocell_experiment||
       !guard.triple_photocell_descriptor)return false;
    const uint16_t candidates=dual_pair_candidate_mask(lux1_tenths,lux2_tenths);
    if(candidate_count(candidates)<2u)return false;
    uint8_t incomplete=0u,complete_count=0u;
    for(uint8_t channel=0u;channel<3u;++channel) {
        bool complete=true;
        for(uint8_t i=0u;i<GUARD_PROFILE_COUNT;++i) {
            if(!(candidates&(uint16_t)(1u<<i)))continue;
            const GuardProfile *profile=&guard.profiles[i];
            bool calibrated=channel==0u?profile->photocell_calibrated:
                channel==1u?profile->photocell2_calibrated:
                            profile->photocell3_calibrated;
            if(!calibrated){complete=false;break;}
        }
        if(complete)++complete_count;
        else incomplete|=(uint8_t)(1u<<channel);
    }
    if(complete_count>=2u)return false;
    if(candidate_mask)*candidate_mask=candidates;
    if(incomplete_channels)*incomplete_channels=incomplete;
    return true;
}
static GuardProfile *unique_pair_or_photocell_match(
    uint32_t lux,uint32_t lux1_tenths,uint32_t lux2_tenths,
    bool photocell1_valid,uint16_t photocell1_adc,
    bool photocell2_valid,uint16_t photocell2_adc,
    bool photocell3_valid,uint16_t photocell3_adc,uint8_t *matches_out) {
    (void)lux;
    uint16_t candidates=dual_pair_candidate_mask(lux1_tenths,lux2_tenths);
    uint8_t matches=candidate_count(candidates);
    GuardProfile *match=single_candidate(candidates);
    if(matches==1u) {
        if(matches_out)*matches_out=1u;
        return match;
    }
    /* Photocells never continue a macro through a missing paired BH match. */
    if(matches>1u&&guard.photocell_experiment&&
       guard.triple_photocell_descriptor) {
        const uint16_t adc[3]={photocell1_adc,photocell2_adc,photocell3_adc};
        const bool valid[3]={photocell1_valid,photocell2_valid,
                             photocell3_valid};
        uint8_t photo_matches=0u;
        GuardProfile *photo=unique_triple_photocell_majority(
            adc,valid,candidates,&photo_matches);
        if(photo_matches==1u) {
            if(matches_out)*matches_out=1u;
            return photo;
        }
    } else if(matches>1u&&guard.photocell_experiment&&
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
static bool project_pair_profile(const GuardProfile *profile,bool secondary,
                                 uint32_t *center,uint32_t *radius);
static bool light_range_axis_outside_saved(const GuardProfile *profile,
                                            bool secondary,int64_t value) {
    uint32_t center=0u,radius=0u;
    if(value<0||!project_pair_profile(profile,secondary,&center,&radius))
        return false;
    return magnitude_i64(value-(int64_t)center)>(uint64_t)radius;
}
static bool light_range_photo_supports_active(
    bool photocell1_valid,uint16_t photocell1_adc,
    bool photocell2_valid,uint16_t photocell2_adc,
    bool photocell3_valid,uint16_t photocell3_adc) {
    if(!guard.photocell_experiment||!guard.triple_photocell_descriptor||
       guard.active<1u||guard.active>GUARD_PROFILE_COUNT)return false;
    const uint16_t adc[3]={photocell1_adc,photocell2_adc,photocell3_adc};
    const bool valid[3]={photocell1_valid,photocell2_valid,
                         photocell3_valid};
    uint8_t matches=0u;
    GuardProfile *match=unique_triple_photocell_majority(
        adc,valid,(uint16_t)(1u<<(guard.active-1u)),&matches);
    return match&&match->id==guard.active&&matches==1u;
}
static void reset_light_range_learning(void) {
    guard.light_range_cal_samples=0u;
    guard.light_range_verify_samples=0u;
    guard.light_range_anchor_mask=0u;
    guard.light_range_mean_sum=0u;
    guard.light_range_difference_sum=0;
    guard.light_range_seed_mean=0u;
    guard.light_range_seed_difference=0;
}
static void begin_light_range_recovery(AbvmVm *vm,uint32_t now) {
    guard.light_range_recovery=true;
    guard.light_range_recovery_ready=false;
    guard.light_range_profile=guard.active;
    guard.light_range_overlay_valid=false;
    guard.light_range_sample_seen=false;
    reset_light_range_learning();
    guard.paused=true;
    if(vm&&vm->status==ABVM_STATUS_RUNNING)
        (void)abvm_pause(vm,now);
    emit(GUARD_EVENT_LIGHT_RANGE_RECOVERY,guard.active,0u,0u,0u,
         "bh1750-out-of-range-paused");
}
static void service_light_range_recovery_sample(
    AbvmVm *vm,uint32_t lux1_tenths,uint32_t lux2_tenths,
    bool photocell1_valid,uint16_t photocell1_adc,
    bool photocell2_valid,uint16_t photocell2_adc,
    bool photocell3_valid,uint16_t photocell3_adc,
    uint32_t sample_at,uint32_t now) {
    (void)now;
    /* Fail closed until explicit operator approval and verified recovery are
     * integrated. This path is currently entered for triple-photocell Guard.
     * Do not install an unapproved RAM overlay or emit an auto-resume event. */
    if(guard.triple_photocell_descriptor)return;
    if(!guard.light_range_recovery||guard.light_range_recovery_ready||
       !vm||guard.light_range_profile<1u||
       guard.light_range_profile>GUARD_PROFILE_COUNT)return;
    if(guard.light_range_sample_seen&&
       sample_at==guard.light_range_last_sample_at)return;
    guard.light_range_sample_seen=true;
    guard.light_range_last_sample_at=sample_at;

    GuardProfile *profile=profile_by_id(guard.light_range_profile);
    if(!profile||!profile->dual_calibrated)return;
    const uint16_t active_bit=(uint16_t)(1u<<(profile->id-1u));
    const bool photo_support=light_range_photo_supports_active(
        photocell1_valid,photocell1_adc,photocell2_valid,photocell2_adc,
        photocell3_valid,photocell3_adc);
    const uint8_t primary=guard_runtime_unique_primary_profile(lux1_tenths);
    const uint8_t secondary=guard_runtime_unique_secondary_profile(lux2_tenths);
    const uint8_t anchor_mask=(uint8_t)((primary==profile->id?1u:0u)|
                                         (secondary==profile->id?2u:0u));

    /* Every sample needs the same saved-calibration BH anchor and LDR vote.
     * Switching the supporting BH axis cannot form a single stable window. */
    if(!photo_support||!anchor_mask||
       (primary&&primary!=profile->id)||
       (secondary&&secondary!=profile->id)||
       (guard.light_range_anchor_mask&&
        guard.light_range_anchor_mask!=anchor_mask)) {
        guard.light_range_overlay_valid=false;
        reset_light_range_learning();
        return;
    }
    if(!guard.light_range_anchor_mask)guard.light_range_anchor_mask=anchor_mask;

    if(guard.light_range_overlay_valid) {
        uint16_t pair_candidates=dual_pair_candidate_mask(lux1_tenths,
                                                           lux2_tenths);
        if(pair_candidates!=active_bit) {
            guard.light_range_overlay_valid=false;
            reset_light_range_learning();
            return;
        }
        if(guard.light_range_verify_samples<GUARD_LIGHT_RANGE_VERIFY_SAMPLES)
            ++guard.light_range_verify_samples;
        if(guard.light_range_verify_samples>=GUARD_LIGHT_RANGE_VERIFY_SAMPLES) {
            guard.light_range_recovery_ready=true;
            emit(GUARD_EVENT_LIGHT_RANGE_RECOVERY,profile->id,0u,0u,
                 (uint32_t)(((uint64_t)lux1_tenths+lux2_tenths+1u)/2u),
                 "bh1750-range-recovered-auto-resume");
        }
        return;
    }

    /* Always collect twelve stable corroborated pairs before verification;
     * even a return to the original paired range cannot bypass this stage. */
    const uint32_t mean=(uint32_t)((uint64_t)lux1_tenths+lux2_tenths);
    const int32_t difference=(int32_t)((int64_t)lux2_tenths-
                                        (int64_t)lux1_tenths);
    uint32_t mean_stability=profile->mean_tolerance_half_tenths/4u;
    uint32_t difference_stability=profile->difference_tolerance_tenths/4u;
    if(mean_stability<1u)mean_stability=1u;
    if(difference_stability<1u)difference_stability=1u;
    bool stable=true;
    if(guard.light_range_cal_samples) {
        stable=magnitude_i64((int64_t)mean-
             guard.light_range_seed_mean)<=mean_stability&&
            magnitude_i64((int64_t)difference-
             guard.light_range_seed_difference)<=difference_stability;
    }
    if(!stable)reset_light_range_learning();
    if(!guard.light_range_cal_samples) {
        guard.light_range_seed_mean=mean;
        guard.light_range_seed_difference=difference;
        guard.light_range_mean_sum=0u;
        guard.light_range_difference_sum=0;
    }
    if(guard.light_range_cal_samples<GUARD_LIGHT_RANGE_CAL_SAMPLES) {
        guard.light_range_mean_sum+=mean;
        guard.light_range_difference_sum+=difference;
        ++guard.light_range_cal_samples;
    }
    if(guard.light_range_cal_samples<GUARD_LIGHT_RANGE_CAL_SAMPLES)return;

    const int64_t observed_mean=(int64_t)(
        guard.light_range_mean_sum/GUARD_LIGHT_RANGE_CAL_SAMPLES);
    const int64_t observed_difference=(int64_t)(
        guard.light_range_difference_sum/GUARD_LIGHT_RANGE_CAL_SAMPLES);
    int64_t mean_center=profile->mean_center_half_tenths;
    int64_t difference_center=profile->difference_center_tenths;
    /* M is L1+L2 and D is L2-L1. Change only the unsupported axis;
     * the supported sensor's stored center remains exactly unchanged.
     * If both axes support the profile, keep both saved centers. */
    if(guard.light_range_anchor_mask==1u&&
       light_range_axis_outside_saved(profile,true,
                                      (observed_mean+observed_difference)/2)) {
        int64_t delta=((observed_mean+observed_difference)-
                       (mean_center+difference_center))/2;
        mean_center+=delta;
        difference_center+=delta;
    } else if(guard.light_range_anchor_mask==2u&&
              light_range_axis_outside_saved(profile,false,
                                             (observed_mean-observed_difference)/2)) {
        int64_t delta=((observed_mean-observed_difference)-
                       (mean_center-difference_center))/2;
        mean_center+=delta;
        difference_center-=delta;
    }
    if(mean_center<0||mean_center>UINT32_MAX||
       difference_center<INT32_MIN||difference_center>INT32_MAX) {
        reset_light_range_learning();
        return;
    }
    const uint64_t mean_limit=(uint64_t)profile->mean_tolerance_half_tenths*3u;
    const uint64_t difference_limit=
        (uint64_t)profile->difference_tolerance_tenths*3u;
    if(!profile->mean_tolerance_half_tenths||
       !profile->difference_tolerance_tenths||
       magnitude_i64((int64_t)mean_center-
          profile->mean_center_half_tenths)>mean_limit||
       magnitude_i64((int64_t)difference_center-
          profile->difference_center_tenths)>difference_limit) {
        reset_light_range_learning();
        return;
    }

    /* This overlay is RAM-only, scoped to this active profile and cleared on
     * Guard stop/start. Persistent profile calibration is never modified. */
    guard.light_range_overlay_mean_center=(uint32_t)mean_center;
    guard.light_range_overlay_difference_center=(int32_t)difference_center;
    guard.light_range_overlay_valid=true;
    guard.light_range_cal_samples=0u;
    guard.light_range_mean_sum=0u;
    guard.light_range_difference_sum=0;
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
bool guard_runtime_triple_photocell_enabled(void) {
    return guard_runtime_photocell_enabled()&&guard.triple_photocell_descriptor;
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
bool guard_runtime_get_profile_photocell3_calibration(uint8_t profile_id,
    uint16_t *center,uint16_t *tolerance,bool *calibrated) {
    GuardProfile *profile=profile_by_id(profile_id);
    if(!guard_runtime_photocell_enabled()||!profile||!center||!tolerance||
       !calibrated)return false;
    *center=profile->photocell3_center;
    *tolerance=profile->photocell3_tolerance;
    *calibrated=profile->photocell3_calibrated;
    return true;
}
bool guard_runtime_profile_matches_photocells(uint8_t profile_id,
    uint16_t adc1,uint16_t adc2) {
    if(!guard_runtime_photocell_enabled()||
       guard.triple_photocell_descriptor||profile_id<1u||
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
bool guard_runtime_profile_matches_photocell_channel(uint8_t profile_id,
    uint8_t channel,uint16_t adc) {
    GuardProfile *profile=profile_by_id(profile_id);
    if(!guard_runtime_triple_photocell_enabled()||!profile||channel>2u)
        return false;
    bool calibrated=channel==0u?profile->photocell_calibrated:
        channel==1u?profile->photocell2_calibrated:
                    profile->photocell3_calibrated;
    uint16_t low=channel==0u?profile->photocell_low:
        channel==1u?profile->photocell2_low:profile->photocell3_low;
    uint16_t high=channel==0u?profile->photocell_high:
        channel==1u?profile->photocell2_high:profile->photocell3_high;
    return calibrated&&adc>=low&&adc<=high;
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
    fit_photocell_ranges(0u);
    optical_epoch_advance(&guard_calibration_epoch);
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
    fit_photocell_ranges(1u);
    optical_epoch_advance(&guard_calibration_epoch);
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
    fit_photocell_ranges(0u);
    fit_photocell_ranges(1u);
    fit_photocell_ranges(2u);
    optical_epoch_advance(&guard_calibration_epoch);
    return true;
}
bool guard_runtime_set_profile_photocell_triple_calibrations_mask(
    uint16_t update_mask,
    const uint16_t centers1[GUARD_PROFILE_COUNT],
    const uint16_t tolerances1[GUARD_PROFILE_COUNT],
    uint16_t calibrated1_mask,
    const uint16_t centers2[GUARD_PROFILE_COUNT],
    const uint16_t tolerances2[GUARD_PROFILE_COUNT],
    uint16_t calibrated2_mask,
    const uint16_t centers3[GUARD_PROFILE_COUNT],
    const uint16_t tolerances3[GUARD_PROFILE_COUNT],
    uint16_t calibrated3_mask) {
    if(!guard_runtime_triple_photocell_enabled()||!update_mask||
       (update_mask&(uint16_t)~0x01ffu)||
       (calibrated1_mask&(uint16_t)~update_mask)||
       (calibrated2_mask&(uint16_t)~update_mask)||
       (calibrated3_mask&(uint16_t)~update_mask)||
       !centers1||!tolerances1||!centers2||!tolerances2||
       !centers3||!tolerances3)return false;
    for(uint8_t i=0u;i<GUARD_PROFILE_COUNT;++i) {
        const uint16_t bit=(uint16_t)(1u<<i);
        if(!(update_mask&bit))continue;
        if(centers1[i]>GUARD_PHOTOCELL_ADC_MAX||!tolerances1[i]||
           tolerances1[i]>GUARD_PHOTOCELL_ADC_MAX||
           centers2[i]>GUARD_PHOTOCELL_ADC_MAX||!tolerances2[i]||
           tolerances2[i]>GUARD_PHOTOCELL_ADC_MAX||
           centers3[i]>GUARD_PHOTOCELL_ADC_MAX||!tolerances3[i]||
           tolerances3[i]>GUARD_PHOTOCELL_ADC_MAX)return false;
    }
    /* Validate the complete selected row set before mutating any live channel.
     * Sync must never leave a half-updated profile in RAM. */
    for(uint8_t i=0u;i<GUARD_PROFILE_COUNT;++i) {
        const uint16_t bit=(uint16_t)(1u<<i);
        if(!(update_mask&bit))continue;
        GuardProfile *profile=&guard.profiles[i];
        profile->photocell_center=centers1[i];
        profile->photocell_tolerance=tolerances1[i];
        profile->photocell_calibrated=(calibrated1_mask&bit)!=0u;
        profile->photocell2_center=centers2[i];
        profile->photocell2_tolerance=tolerances2[i];
        profile->photocell2_calibrated=(calibrated2_mask&bit)!=0u;
        profile->photocell3_center=centers3[i];
        profile->photocell3_tolerance=tolerances3[i];
        profile->photocell3_calibrated=(calibrated3_mask&bit)!=0u;
    }
    fit_photocell_ranges(0u);
    fit_photocell_ranges(1u);
    fit_photocell_ranges(2u);
    optical_epoch_advance(&guard_calibration_epoch);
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
    fit_photocell_ranges(0u);
    fit_photocell_ranges(1u);
    fit_photocell_ranges(2u);
    optical_epoch_advance(&guard_calibration_epoch);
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
    optical_epoch_advance(&guard_calibration_epoch);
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
    optical_epoch_advance(&guard_calibration_epoch);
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
static void trip_photocell_connection(AbvmVm *vm,uint32_t now,
                                      uint8_t channel,uint16_t adc) {
    static const char *const reasons[3]={
        "photocell-1-below-threshold",
        "photocell-2-below-threshold",
        "photocell-3-below-threshold",
    };
    static const char *const stale_reasons[3]={
        "photocell-1-sample-stale",
        "photocell-2-sample-stale",
        "photocell-3-sample-stale",
    };
    guard.paused=true;
    guard.photocell_tripped=true;
    guard.photocell_recovered_mask=0u;
    guard.photocell_trip_channel=channel;
    guard.photocell_trip_adc=adc;
    memset(guard.photocell_disconnect_above,0,
           sizeof(guard.photocell_disconnect_above));
    if(vm&&vm->status==ABVM_STATUS_RUNNING)
        (void)abvm_pause(vm,now);
    emit(GUARD_EVENT_PHOTOCELL_TRIPPED,guard.active,0u,channel,adc,
         adc==UINT16_MAX?stale_reasons[channel-1u]:reasons[channel-1u]);
}
static void monitor_photocell_connection(AbvmVm *vm,uint32_t now) {
    if(!guard.running||!guard.photocell_disconnect_policy||
       !guard.photocell_disconnect_threshold)return;
    uint16_t adc[3]={0u,0u,0u};
    uint32_t millivolts=0u,age[3]={0u,0u,0u};
    bool valid[3];
    valid[0]=photocell_sensor_latest(&adc[0],&millivolts,&age[0],now);
    valid[1]=photocell_sensor_latest_second(&adc[1],&millivolts,&age[1],now);
    valid[2]=photocell_sensor_latest_third(&adc[2],&millivolts,&age[2],now);
    bool tripped_before_sample=guard.photocell_tripped;
    for(uint8_t channel=0u;channel<3u;++channel) {
        if(!valid[channel]) {
            guard.photocell_disconnect_below[channel]=0u;
            guard.photocell_disconnect_above[channel]=0u;
            guard.photocell_recovered_mask&=(uint8_t)~(1u<<channel);
            if(!guard.photocell_tripped)
                trip_photocell_connection(vm,now,(uint8_t)(channel+1u),
                                          UINT16_MAX);
            continue;
        }
        uint32_t sample_at=now-age[channel];
        if(guard.photocell_sample_seen[channel]&&
           sample_at==guard.photocell_last_sample_at[channel])continue;
        guard.photocell_sample_seen[channel]=true;
        guard.photocell_last_sample_at[channel]=sample_at;
        if(guard.photocell_tripped&&!tripped_before_sample)continue;
        if(adc[channel]<guard.photocell_disconnect_threshold) {
            guard.photocell_disconnect_above[channel]=0u;
            guard.photocell_recovered_mask&=(uint8_t)~(1u<<channel);
            if(guard.photocell_disconnect_below[channel]<
               guard.photocell_disconnect_confirm_samples)
                ++guard.photocell_disconnect_below[channel];
            if(guard.photocell_disconnect_below[channel]>=
                   guard.photocell_disconnect_confirm_samples&&
               !guard.photocell_tripped)
                trip_photocell_connection(vm,now,(uint8_t)(channel+1u),
                                          adc[channel]);
        } else {
            guard.photocell_disconnect_below[channel]=0u;
            if(guard.photocell_disconnect_above[channel]<
               guard.photocell_disconnect_confirm_samples)
                ++guard.photocell_disconnect_above[channel];
            if(tripped_before_sample&&guard.photocell_tripped&&
               guard.photocell_disconnect_above[channel]>=
                   guard.photocell_disconnect_confirm_samples)
                guard.photocell_recovered_mask|=(uint8_t)(1u<<channel);
        }
    }
}
void guard_runtime_photocell_safety_service(AbvmVm *vm,uint32_t now) {
    monitor_photocell_connection(vm,now);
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
    if (!light_trigger_enabled(profile_id)) {
        if (guard.active == profile_id) guard.active = 0u;
        if (guard.candidate == profile_id) guard.candidate = 0u;
        if (guard.last_stable == profile_id) guard.last_stable = 0u;
        emit(GUARD_EVENT_DENIED, profile_id, 0u, 0u, lux,
             "light-trigger-disabled");
        return;
    }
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
        } else {
            /*
             * A rejected Game observation is not a stable optical latch.
             * Loading may have been missed or too brief; keep evaluating the
             * scene so a later valid stage/explicit catch-up can reconsider it.
             */
            guard.active=0u;
            guard.candidate=0u;
            guard.last_stable=0u;
            emit(GUARD_EVENT_DENIED, profile_id, 0u, 0u, lux,
                 "game-not-expected");
        }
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
    optical_epoch_advance(&guard_calibration_epoch);
    program_tolerances_valid = false;
    program_binding_valid = false;
    memset(program_binding, 0, sizeof(program_binding));
    memset(program_tolerances, 0, sizeof(program_tolerances));
    memset(&program_calibration, 0, sizeof(program_calibration));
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
    else if(version==GUARD_VERSION_V9||version==GUARD_VERSION_V10||
            version==GUARD_VERSION_V11)
        profile_size=GUARD_PROFILE_SIZE_V9;
    uint32_t base_size=8u+GUARD_PROFILE_COUNT*profile_size;
    uint32_t cue_table_size=4u+GUARD_BUZZER_CUE_COUNT*GUARD_BUZZER_CUE_SIZE;
    bool has_system_cues=version==GUARD_VERSION_V5;
    if(version==GUARD_VERSION_V6||version==GUARD_VERSION_V7||
       version==GUARD_VERSION_V8||version==GUARD_VERSION_V9) {
        if(size==base_size+cue_table_size)has_system_cues=true;
        else if(size==base_size)has_system_cues=false;
        else return false;
    }
    if(version==GUARD_VERSION_V10||version==GUARD_VERSION_V11) {
        uint32_t v11_extra=version==GUARD_VERSION_V11?
            GUARD_LIGHT_TRIGGER_FLAGS_SIZE:0u;
        if(size==base_size+GUARD_PHOTOCELL_POLICY_SIZE+
                 v11_extra+cue_table_size)
            has_system_cues=true;
        else if(size==base_size+GUARD_PHOTOCELL_POLICY_SIZE+v11_extra)
            has_system_cues=false;
        else return false;
    }
    uint32_t expected_size=base_size+(has_system_cues?cue_table_size:0u);
    if(version==GUARD_VERSION_V10||version==GUARD_VERSION_V11)
        expected_size+=GUARD_PHOTOCELL_POLICY_SIZE;
    if(version==GUARD_VERSION_V11)
        expected_size+=GUARD_LIGHT_TRIGGER_FLAGS_SIZE;
    if ((version!=GUARD_VERSION_V1&&version!=GUARD_VERSION_V2&&
         version!=GUARD_VERSION_V3&&version!=GUARD_VERSION_V4&&
         version!=GUARD_VERSION_V5&&version!=GUARD_VERSION_V6&&
         version!=GUARD_VERSION_V7&&version!=GUARD_VERSION_V8&&
         version!=GUARD_VERSION_V9&&version!=GUARD_VERSION_V10&&
         version!=GUARD_VERSION_V11) ||
        size != expected_size ||
        payload[1] != GUARD_PROFILE_COUNT || payload[2] > 1u ||
        (version<GUARD_VERSION_V3&&payload[3]) ||
        (version>=GUARD_VERSION_V3&&(!payload[3]||payload[3]>60u)))
        return false;
    guard.dual_sensor=version==GUARD_VERSION_V6||version==GUARD_VERSION_V7||
                      version==GUARD_VERSION_V8||version==GUARD_VERSION_V9||
                      version==GUARD_VERSION_V10||version==GUARD_VERSION_V11;
    guard.photocell_experiment=version==GUARD_VERSION_V8||
                               version==GUARD_VERSION_V9||
                               version==GUARD_VERSION_V10||
                               version==GUARD_VERSION_V11;
    guard.triple_photocell_descriptor=version==GUARD_VERSION_V9||
                                      version==GUARD_VERSION_V10||
                                      version==GUARD_VERSION_V11;
    guard.photocell_disconnect_policy=version==GUARD_VERSION_V10||
                                      version==GUARD_VERSION_V11;
    guard.light_trigger_overrides=version==GUARD_VERSION_V11;
    guard.light_trigger_flags=GUARD_LIGHT_TRIGGER_ALL;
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
        profile->photocell3_calibrated=false;
        profile->photocell3_center=0u;
        profile->photocell3_tolerance=150u;
        if(version==GUARD_VERSION_V4||version==GUARD_VERSION_V5||
           version==GUARD_VERSION_V6||version==GUARD_VERSION_V7||
           version==GUARD_VERSION_V8||version==GUARD_VERSION_V9||
           version==GUARD_VERSION_V10||version==GUARD_VERSION_V11){
            profile->custom_count=item[24];profile->custom_volume=item[25];
            profile->custom_envelope=item[26];
            if(profile->custom_count>8u||!profile->custom_volume||profile->custom_volume>100u||
               profile->custom_envelope>3u||
               (version==GUARD_VERSION_V7?item[27]>1u:
                version==GUARD_VERSION_V8?item[27]>3u:
                (version==GUARD_VERSION_V9||version==GUARD_VERSION_V10||
                 version==GUARD_VERSION_V11)
                    ?item[27]>15u:item[27]!=0u))
                return false;
            profile->dual_calibrated = version==GUARD_VERSION_V6 ||
                ((version==GUARD_VERSION_V7||version==GUARD_VERSION_V8||
                  version==GUARD_VERSION_V9||version==GUARD_VERSION_V10||
                  version==GUARD_VERSION_V11)&&
                 (item[27]&1u)!=0u);
            profile->photocell_calibrated=
                (version==GUARD_VERSION_V8||version==GUARD_VERSION_V9||
                 version==GUARD_VERSION_V10||version==GUARD_VERSION_V11)&&
                (item[27]&2u)!=0u;
            profile->photocell2_calibrated=
                (version==GUARD_VERSION_V9||version==GUARD_VERSION_V10||
                 version==GUARD_VERSION_V11)&&
                (item[27]&4u)!=0u;
            profile->photocell3_calibrated=
                (version==GUARD_VERSION_V9||version==GUARD_VERSION_V10||
                 version==GUARD_VERSION_V11)&&
                (item[27]&8u)!=0u;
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
           version==GUARD_VERSION_V8||version==GUARD_VERSION_V9||
           version==GUARD_VERSION_V10||version==GUARD_VERSION_V11){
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
            } else if(version==GUARD_VERSION_V9||
                      version==GUARD_VERSION_V10||
                      version==GUARD_VERSION_V11) {
                const uint8_t *photo=axes+16u;
                profile->photocell_center=read_u16_le(photo);
                profile->photocell_tolerance=read_u16_le(photo+2u);
                profile->photocell2_center=read_u16_le(photo+4u);
                profile->photocell2_tolerance=read_u16_le(photo+6u);
                profile->photocell3_center=read_u16_le(photo+8u);
                profile->photocell3_tolerance=read_u16_le(photo+10u);
                if(profile->photocell_center>GUARD_PHOTOCELL_ADC_MAX||
                   !profile->photocell_tolerance||
                   profile->photocell_tolerance>GUARD_PHOTOCELL_ADC_MAX||
                   profile->photocell2_center>GUARD_PHOTOCELL_ADC_MAX||
                   !profile->photocell2_tolerance||
                   profile->photocell2_tolerance>GUARD_PHOTOCELL_ADC_MAX||
                   profile->photocell3_center>GUARD_PHOTOCELL_ADC_MAX||
                   !profile->photocell3_tolerance||
                   profile->photocell3_tolerance>GUARD_PHOTOCELL_ADC_MAX)
                    return false;
            }
        }
        if ((version==GUARD_VERSION_V1&&item[1]!=1u) ||
            profile->calibration_cue>100u ||
            (version<GUARD_VERSION_V4&&profile->calibration_cue<1u) ||
            (version==GUARD_VERSION_V4&&
             ((profile->calibration_cue==0u)!=(profile->custom_count>0u))) ||
            ((version==GUARD_VERSION_V5||version==GUARD_VERSION_V6||
              version==GUARD_VERSION_V8||version==GUARD_VERSION_V9||
              version==GUARD_VERSION_V10||version==GUARD_VERSION_V11)&&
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
    if(guard.photocell_disconnect_policy) {
        uint32_t policy_offset=base_size+(has_system_cues?cue_table_size:0u);
        const uint8_t *policy=payload+policy_offset;
        guard.photocell_disconnect_threshold=read_u16_le(policy);
        guard.photocell_disconnect_confirm_samples=policy[2];
        if(guard.photocell_disconnect_threshold>GUARD_PHOTOCELL_ADC_MAX||
           guard.photocell_disconnect_confirm_samples!=
               GUARD_PHOTOCELL_CONFIRM_SAMPLES||policy[3]!=0u)
            return false;
    }
    if(guard.light_trigger_overrides) {
        uint32_t flags_offset=base_size+
            (has_system_cues?cue_table_size:0u)+
            GUARD_PHOTOCELL_POLICY_SIZE;
        guard.light_trigger_flags=payload[flags_offset];
        if(guard.light_trigger_flags&~GUARD_LIGHT_TRIGGER_ALL)
            return false;
    }
    if(guard.photocell_experiment) {
        fit_photocell_ranges(0u);
        if(guard.triple_photocell_descriptor) {
            fit_photocell_ranges(1u);
            fit_photocell_ranges(2u);
        }
    }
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
    if (guard.available && guard.dual_sensor && guard.photocell_experiment &&
        guard.triple_photocell_descriptor) {
        for (uint8_t i = 0u; i < GUARD_PROFILE_COUNT; ++i) {
            const GuardProfile *p = &guard.profiles[i];
            GuardBankCalibrationRow *r = &program_calibration.rows[p->id - 1u];
            r->dual_calibrated = p->dual_calibrated;
            r->mean_center_half_tenths = p->mean_center_half_tenths;
            r->mean_tolerance_half_tenths = p->mean_tolerance_half_tenths;
            r->difference_center_tenths = p->difference_center_tenths;
            r->difference_tolerance_tenths = p->difference_tolerance_tenths;
            r->photocell_calibrated[0] = p->photocell_calibrated;
            r->photocell_calibrated[1] = p->photocell2_calibrated;
            r->photocell_calibrated[2] = p->photocell3_calibrated;
            r->photocell_center[0] = p->photocell_center;
            r->photocell_center[1] = p->photocell2_center;
            r->photocell_center[2] = p->photocell3_center;
            r->photocell_tolerance[0] = p->photocell_tolerance;
            r->photocell_tolerance[1] = p->photocell2_tolerance;
            r->photocell_tolerance[2] = p->photocell3_tolerance;
            GuardProgramTolerances *t = &program_tolerances[p->id - 1u];
            t->mean_half_tenths = p->mean_tolerance_half_tenths;
            t->difference_tenths = p->difference_tolerance_tenths;
            t->photocell_adc[0] = p->photocell_tolerance;
            t->photocell_adc[1] = p->photocell2_tolerance;
            t->photocell_adc[2] = p->photocell3_tolerance;
        }
        program_tolerances_valid = true;
        memcpy(program_binding, vm->header.program_sha256, sizeof(program_binding));
        for (size_t i = 0; i < sizeof(program_binding); ++i)
            if (program_binding[i]) program_binding_valid = true;
    }
    return guard.available;
}
/* Complete replacement rather than a partial overlay: no prior bank value or
 * calibration flag survives in an absent row. Runs on the caller's execution
 * context; the caller is responsible for excluding concurrent users. */
bool guard_runtime_replace_bank_calibration(const GuardBankCalibration *bank) {
    if (!bank || !guard.available || !guard.dual_sensor ||
        !guard.triple_photocell_descriptor || guard.running || guard.paused ||
        guard_calibration_epoch.exhausted ||
        guard_calibration_epoch.value == UINT32_MAX) return false;
    for (uint8_t i = 0u; i < GUARD_PROFILE_COUNT; ++i) {
        const GuardBankCalibrationRow *row = &bank->rows[i];
        if (!profile_by_id((uint8_t)(i + 1u))) return false;
        if (row->dual_calibrated &&
            (row->mean_center_half_tenths > 20000000u ||
             row->difference_center_tenths < -10000000 ||
             row->difference_center_tenths > 10000000 ||
             !row->mean_tolerance_half_tenths ||
             row->mean_tolerance_half_tenths > 20000000u ||
             !row->difference_tolerance_tenths ||
             row->difference_tolerance_tenths > 10000000u)) return false;
        for (uint8_t j = 0u; j < 3u; ++j)
            if (row->photocell_calibrated[j] &&
                (row->photocell_center[j] > GUARD_PHOTOCELL_ADC_MAX ||
                 !row->photocell_tolerance[j] ||
                 row->photocell_tolerance[j] > GUARD_PHOTOCELL_ADC_MAX))
                return false;
    }
    for (uint8_t i = 0u; i < GUARD_PROFILE_COUNT; ++i) {
        const GuardBankCalibrationRow *row = &bank->rows[i];
        GuardProfile *profile = profile_by_id((uint8_t)(i + 1u));
        profile->dual_calibrated = row->dual_calibrated;
        profile->mean_center_half_tenths = row->dual_calibrated ? row->mean_center_half_tenths : 0u;
        profile->mean_tolerance_half_tenths = row->dual_calibrated ? row->mean_tolerance_half_tenths : 1u;
        profile->difference_center_tenths = row->dual_calibrated ? row->difference_center_tenths : 0;
        profile->difference_tolerance_tenths = row->dual_calibrated ? row->difference_tolerance_tenths : 1u;
        profile->photocell_calibrated = row->photocell_calibrated[0];
        profile->photocell2_calibrated = row->photocell_calibrated[1];
        profile->photocell3_calibrated = row->photocell_calibrated[2];
        profile->photocell_center = row->photocell_calibrated[0] ? row->photocell_center[0] : 0u;
        profile->photocell2_center = row->photocell_calibrated[1] ? row->photocell_center[1] : 0u;
        profile->photocell3_center = row->photocell_calibrated[2] ? row->photocell_center[2] : 0u;
        profile->photocell_tolerance = row->photocell_calibrated[0] ? row->photocell_tolerance[0] : 150u;
        profile->photocell2_tolerance = row->photocell_calibrated[1] ? row->photocell_tolerance[1] : 150u;
        profile->photocell3_tolerance = row->photocell_calibrated[2] ? row->photocell_tolerance[2] : 150u;
        profile->photocell_low = profile->photocell_high = 0u;
        profile->photocell2_low = profile->photocell2_high = 0u;
        profile->photocell3_low = profile->photocell3_high = 0u;
    }
    fit_photocell_ranges(0u); fit_photocell_ranges(1u); fit_photocell_ranges(2u);
    optical_epoch_advance(&guard_calibration_epoch);
    return true;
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
/* Bounded by the current underlying sensor drivers' freshness contract. The
 * pair-only skew check is insufficient for a five-channel recovery window. */
bool guard_runtime_capture_optical_snapshot(uint32_t now, uint32_t max_age_ms,
    uint32_t max_skew_ms, GuardOpticalSnapshot *out) {
    if(!out)return false;
    memset(out,0,sizeof(*out));
    if(!guard.running||!guard.dual_sensor||!guard.triple_photocell_descriptor||
       !max_age_ms||max_age_ms>1000u||max_skew_ms>GUARD_PAIR_MAX_AGE_SKEW_MS||
       max_skew_ms>max_age_ms)return false;
    LightSensorSnapshot pair;
    if(!paired_snapshot_ready(now,&pair)||!pair.secondary_present)return false;
    uint16_t adc[3]={0u,0u,0u};
    uint32_t mv[3]={0u,0u,0u};
    uint32_t age[5]={pair.primary_age_ms,pair.secondary_age_ms,0u,0u,0u};
    if(!photocell_sensor_latest(&adc[0],&mv[0],&age[2],now)||
       !photocell_sensor_latest_second(&adc[1],&mv[1],&age[3],now)||
       !photocell_sensor_latest_third(&adc[2],&mv[2],&age[4],now))return false;
    for(unsigned i=0u;i<3u;++i)
        if(adc[i]>GUARD_PHOTOCELL_ADC_MAX)return false;
    uint32_t oldest=0u,newest=UINT32_MAX;
    for(unsigned i=0u;i<5u;++i) {
        if(age[i]>max_age_ms)return false;
        if(age[i]>oldest)oldest=age[i];
        if(age[i]<newest)newest=age[i];
    }
    if(oldest-newest>max_skew_ms)return false;
    out->lux_tenths[0]=pair.primary_lux_tenths;
    out->lux_tenths[1]=pair.secondary_lux_tenths;
    for(unsigned i=0u;i<3u;++i)out->photocell_adc[i]=adc[i];
    for(unsigned i=0u;i<5u;++i)out->sample_at[i]=now-age[i];
    return true;
}
/* Conservative diagnostic for later integration, not an authorization gate.
 * Use untrimmed center/tolerance intervals so fit_photocell_ranges cannot hide
 * overlap. Pair comparison uses live Guard calibration; an overlay invalidates
 * the assessment. All BH profiles must be calibrated, and every BH candidate
 * must have three calibrated LDRs, otherwise another match could be hidden. */
GuardReturnScene guard_runtime_assess_return_scene(uint8_t previous_profile,
    uint32_t now,uint32_t max_age_ms,uint32_t max_skew_ms,
    GuardOpticalSnapshot *out) {
    if(!out)return GUARD_RETURN_SCENE_UNAVAILABLE;
    memset(out,0,sizeof(*out));
    if(previous_profile<1u||previous_profile>GUARD_PROFILE_COUNT||
       guard.light_range_overlay_valid||
       !guard_runtime_capture_optical_snapshot(now,max_age_ms,max_skew_ms,out))
        return GUARD_RETURN_SCENE_UNAVAILABLE;
    for(unsigned i=0u;i<GUARD_PROFILE_COUNT;++i)
        if(!guard.profiles[i].dual_calibrated)
            return GUARD_RETURN_SCENE_UNAVAILABLE;
    uint16_t candidates=dual_pair_candidate_mask(out->lux_tenths[0],out->lux_tenths[1]);
    unsigned count=0u; uint8_t match=0u;
    for(unsigned i=0u;i<GUARD_PROFILE_COUNT;++i) {
        if(!(candidates&(uint16_t)(1u<<i)))continue;
        const GuardProfile *p=&guard.profiles[i];
        if(!p->photocell_calibrated||!p->photocell2_calibrated||
           !p->photocell3_calibrated)
            return GUARD_RETURN_SCENE_UNAVAILABLE;
        const uint16_t center[3]={p->photocell_center,p->photocell2_center,p->photocell3_center};
        const uint16_t tolerance[3]={p->photocell_tolerance,p->photocell2_tolerance,p->photocell3_tolerance};
        unsigned votes=0u;
        for(unsigned j=0u;j<3u;++j) {
            if(!tolerance[j])return GUARD_RETURN_SCENE_UNAVAILABLE;
            if(magnitude_i64((int64_t)out->photocell_adc[j]-center[j])<=tolerance[j])++votes;
        }
        if(votes>=2u){++count;match=p->id;}
    }
    if(count!=1u)return GUARD_RETURN_SCENE_AMBIGUOUS;
    return match==previous_profile?GUARD_RETURN_SCENE_PREVIOUS:GUARD_RETURN_SCENE_OTHER;
}
bool guard_runtime_photocell_threshold_enabled(void) {
    return guard.photocell_disconnect_policy&&
           guard.photocell_disconnect_threshold>0u;
}
uint16_t guard_runtime_photocell_disconnect_threshold(void) {
    return guard.photocell_disconnect_threshold;
}
bool guard_runtime_photocells_ready(uint32_t now,uint8_t *bad_channel,
                                    uint16_t *bad_adc) {
    if(bad_channel)*bad_channel=0u;
    if(bad_adc)*bad_adc=0u;
    if(!guard_runtime_photocell_threshold_enabled())return true;
    uint16_t adc[3]={0u,0u,0u};
    uint32_t millivolts=0u,age=0u;
    bool valid[3];
    valid[0]=photocell_sensor_latest(&adc[0],&millivolts,&age,now);
    valid[1]=photocell_sensor_latest_second(&adc[1],&millivolts,&age,now);
    valid[2]=photocell_sensor_latest_third(&adc[2],&millivolts,&age,now);
    for(uint8_t channel=0u;channel<3u;++channel) {
        if(!valid[channel]||adc[channel]<guard.photocell_disconnect_threshold) {
            if(bad_channel)*bad_channel=(uint8_t)(channel+1u);
            if(bad_adc)*bad_adc=valid[channel]?adc[channel]:UINT16_MAX;
            return false;
        }
    }
    return true;
}
bool guard_runtime_photocell_tripped(void) {
    return guard.photocell_tripped;
}
bool guard_runtime_photocells_recovered(void) {
    return !guard.photocell_tripped||guard.photocell_recovered_mask==0x07u;
}
uint8_t guard_runtime_photocell_trip_channel(void) {
    return guard.photocell_trip_channel;
}
uint16_t guard_runtime_photocell_trip_adc(void) {
    return guard.photocell_trip_adc;
}
static uint8_t coherent_photocell_mask(const bool valid[3],
                                       const uint32_t ages[3]) {
    uint8_t available=0u;
    for(uint8_t channel=0u;channel<3u;++channel)
        if(valid[channel])available|=(uint8_t)(1u<<channel);
    uint8_t best=0u,best_count=0u;
    uint32_t best_max_age=UINT32_MAX,best_span=UINT32_MAX;
    for(uint8_t subset=1u;subset<8u;++subset) {
        if((subset&available)!=subset)continue;
        uint8_t count=0u;
        uint32_t oldest=0u,newest=UINT32_MAX;
        for(uint8_t channel=0u;channel<3u;++channel)
            if(subset&(uint8_t)(1u<<channel)) {
                ++count;
                if(ages[channel]>oldest)oldest=ages[channel];
                if(ages[channel]<newest)newest=ages[channel];
            }
        const uint32_t span=oldest-newest;
        if(span>GUARD_PAIR_MAX_AGE_SKEW_MS)continue;
        if(count>best_count||
           (count==best_count&&span<best_span)||
           (count==best_count&&span==best_span&&oldest<best_max_age)) {
            best=subset;
            best_count=count;
            best_span=span;
            best_max_age=oldest;
        }
    }
    return best;
}
static bool observe_latest_light(AbvmVm *vm,uint32_t now) {
    if(guard.dual_sensor) {
        LightSensorSnapshot snapshot;
        if(!paired_snapshot_ready(now,&snapshot))return false;
        uint32_t age=snapshot.primary_age_ms>snapshot.secondary_age_ms
            ?snapshot.primary_age_ms:snapshot.secondary_age_ms;
        guard.last_good_sample_at=now-age;
        uint16_t photocell_adc=0u,photocell2_adc=0u,photocell3_adc=0u;
        uint32_t photocell_mv=0u,photocell_age=0u;
        uint32_t photocell2_mv=0u,photocell2_age=0u;
        uint32_t photocell3_mv=0u,photocell3_age=0u;
        bool photocell_valid=guard.photocell_experiment&&
            photocell_sensor_latest(&photocell_adc,&photocell_mv,
                                    &photocell_age,now);
        bool photocell2_valid=guard.photocell_experiment&&
            photocell_sensor_latest_second(&photocell2_adc,&photocell2_mv,
                                           &photocell2_age,now);
        bool photocell3_valid=guard.triple_photocell_descriptor&&
            photocell_sensor_latest_third(&photocell3_adc,&photocell3_mv,
                                          &photocell3_age,now);
        if(guard.triple_photocell_descriptor) {
            const bool valid[3]={photocell_valid,photocell2_valid,
                                 photocell3_valid};
            const uint32_t ages[3]={photocell_age,photocell2_age,
                                    photocell3_age};
            const uint8_t coherent=coherent_photocell_mask(valid,ages);
            photocell_valid=(coherent&1u)!=0u;
            photocell2_valid=(coherent&2u)!=0u;
            photocell3_valid=(coherent&4u)!=0u;
        } else if(photocell_valid&&photocell2_valid) {
            uint32_t photo_skew=photocell_age>photocell2_age
                ?photocell_age-photocell2_age
                :photocell2_age-photocell_age;
            if(photo_skew>GUARD_PAIR_MAX_AGE_SKEW_MS)
                photocell_valid=photocell2_valid=false;
        }
        (void)photocell_mv;
        (void)photocell2_mv;
        (void)photocell3_mv;
        if(guard.triple_photocell_descriptor)
            observe_pair_triple_at(vm,
                snapshot.primary_lux_tenths,snapshot.secondary_lux_tenths,
                photocell_valid,photocell_adc,photocell2_valid,
                photocell2_adc,photocell3_valid,photocell3_adc,now,
                now-age);
        else
            guard_runtime_observe_pair_with_photocells(vm,
                snapshot.primary_lux_tenths,snapshot.secondary_lux_tenths,
                photocell_valid,photocell_adc,photocell2_valid,
                photocell2_adc,now);
        return true;
    }
    uint32_t lux,age;
    if(!light_sensor_latest(&lux,&age,now))return false;
    guard.last_good_sample_at=now-age;
    guard_runtime_observe(vm,lux,now);
    return true;
}
bool guard_runtime_start(uint32_t now) {
    if (!guard.available) return false;
    if(!guard_runtime_photocells_ready(now,NULL,NULL))return false;
    if(guard.dual_sensor) {
        LightSensorSnapshot snapshot;
        if(!paired_snapshot_ready(now,&snapshot))return false;
    }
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
    guard.startup_unknown_tracking=false;
    guard.missing_calibration_profile=0u;
    guard.photocell_tripped=false;
    guard.light_range_recovery=false;
    guard.light_range_recovery_ready=false;
    guard.light_range_overlay_valid=false;
    guard.light_range_trip_sample_seen=false;
    guard.light_range_sample_seen=false;
    guard.light_range_profile=0u;
    guard.light_range_trip_samples=0u;
    guard.light_range_trip_last_sample_at=0u;
    guard.light_range_last_sample_at=0u;
    reset_light_range_learning();
    guard.photocell_recovered_mask=0u;
    guard.photocell_trip_channel=0u;
    guard.photocell_trip_adc=0u;
    memset(guard.photocell_disconnect_below,0,
           sizeof(guard.photocell_disconnect_below));
    memset(guard.photocell_disconnect_above,0,
           sizeof(guard.photocell_disconnect_above));
    memset(guard.photocell_sample_seen,0,sizeof(guard.photocell_sample_seen));
    guard.manual_game_catchup=false;
    guard.watchdog_deadline=0u;
    guard.whisper_was_active=false;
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
    guard.startup_unknown_tracking=false;
    guard.missing_calibration_profile=0u;
    guard.photocell_tripped=false;
    guard.light_range_recovery=false;
    guard.light_range_recovery_ready=false;
    guard.light_range_overlay_valid=false;
    guard.light_range_trip_sample_seen=false;
    guard.light_range_sample_seen=false;
    guard.light_range_profile=0u;
    guard.light_range_trip_samples=0u;
    guard.light_range_trip_last_sample_at=0u;
    guard.light_range_last_sample_at=0u;
    reset_light_range_learning();
    guard.photocell_recovered_mask=0u;
    guard.photocell_trip_channel=0u;
    guard.photocell_trip_adc=0u;
    memset(guard.photocell_disconnect_below,0,
           sizeof(guard.photocell_disconnect_below));
    memset(guard.photocell_disconnect_above,0,
           sizeof(guard.photocell_disconnect_above));
    memset(guard.photocell_sample_seen,0,sizeof(guard.photocell_sample_seen));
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
    if(guard.missing_calibration_profile &&
       !guard_runtime_profile_pair_calibrated(guard.missing_calibration_profile))
        return false;
    if(guard.light_range_recovery&&!guard.light_range_recovery_ready)
        return false;
    if(guard.photocell_tripped&&!guard_runtime_photocells_recovered())
        return false;
    guard.paused = false;
    if(guard.missing_calibration_profile && guard.watchdog_enabled) {
        /* Calibration can take longer than the watchdog window. Restart its
         * window on the next service instead of timing out during the pause. */
        guard.stage_started_at=0u;
        guard.watchdog_deadline=0u;
    }
    guard.missing_calibration_profile=0u;
    if(guard.light_range_recovery) {
        guard.light_range_recovery=false;
        guard.light_range_recovery_ready=false;
        guard.light_range_trip_samples=0u;
        guard.light_range_trip_sample_seen=false;
        guard.light_range_sample_seen=false;
        reset_light_range_learning();
    }
    if(guard.photocell_tripped) {
        guard.photocell_tripped=false;
        guard.photocell_recovered_mask=0u;
        guard.photocell_trip_channel=0u;
        guard.photocell_trip_adc=0u;
        memset(guard.photocell_disconnect_below,0,
               sizeof(guard.photocell_disconnect_below));
        memset(guard.photocell_disconnect_above,0,
               sizeof(guard.photocell_disconnect_above));
    }
    if(guard.watchdog_tripped) {
        bool loading_was_expected=guard.stage==3u;
        guard.watchdog_tripped=false;
        guard.manual_game_catchup=
            loading_was_expected;
        guard.stage_started_at=0u;
        guard.watchdog_deadline=0u;
        guard.active=guard.candidate=guard.last_stable=0u;
        guard.startup_unknown_tracking=false;
    }
    return true;
}
void guard_runtime_service(AbvmVm *vm, uint32_t now) {
    if (!guard.running || !vm) return;
    guard_runtime_photocell_safety_service(vm,now);
    if(guard.paused||vm->status==ABVM_STATUS_PAUSED||
       vm->status==ABVM_STATUS_RUNNING)
        guard.startup_unknown_tracking=false;
    if((guard.paused||vm->status==ABVM_STATUS_PAUSED)&&
       !guard.light_range_recovery)return;
    /* Only after the current ordered route has completed (or Startup has
     * completed after a restart). Do not interrupt a running macro merely
     * because a later profile is uncalibrated. No claim about the scene is
     * made: this identifies the next ordered requirement, not the light. */
    if(!guard.light_range_recovery && guard.triple_photocell_descriptor &&
       guard.stage>=1u &&
       guard.stage<5u && vm->status==ABVM_STATUS_COMPLETE &&
       !guard.dc_then_login_pending) {
        GuardProfile *current=profile_by_id(guard.stage);
        bool ordered_complete=current&&vm->route_id==current->route_id;
        bool startup_complete=guard.stage==1u&&guard.watchdog_enabled&&
            vm->route_id==GUARD_ROUTE_STARTUP;
        uint8_t required=(uint8_t)(guard.stage+1u);
        if((ordered_complete||startup_complete)&&
           !guard_runtime_profile_pair_calibrated(required)) {
            guard.missing_calibration_profile=required;
            guard.paused=true;
            emit(GUARD_EVENT_REQUIRED_CALIBRATION_MISSING,required,0u,0u,0u,
                 "required-bh-pair-uncalibrated");
            return;
        }
    }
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
        if(!light_trigger_enabled(guard.whisper_pending_profile)) {
            guard.whisper_pending=false;
            guard.whisper_pending_replaces_targeted=false;
            return;
        }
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
            if(!light_trigger_enabled(8u)) {
                guard.whisper_followup_pending=false;
            } else if(vm->status==ABVM_STATUS_RUNNING&&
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
    if(!observe_latest_light(vm,now)) {
        guard.startup_unknown_tracking=false;
        if(reached(now,guard.last_good_sample_at+guard.sensor_timeout_ms))
            fault(vm,now,guard.dual_sensor?
                  "sensor-pair-timeout":"sensor-timeout");
    }
}
void guard_runtime_set_input_locked(bool locked){guard.input_locked=locked;}
static void observe_common(AbvmVm *vm,uint32_t lux,uint32_t lux1_tenths,
                           uint32_t lux2_tenths,bool dual,
                           bool photocell1_valid,uint16_t photocell1_adc,
                           bool photocell2_valid,uint16_t photocell2_adc,
                           bool photocell3_valid,uint16_t photocell3_adc,
                           uint32_t now,uint32_t sample_at) {
    if (!guard.running || !vm) return;
    if(dual!=guard.dual_sensor) {
        guard.candidate=0u;
        return;
    }
    if(guard.light_range_recovery) {
        if(dual)service_light_range_recovery_sample(
            vm,lux1_tenths,lux2_tenths,photocell1_valid,photocell1_adc,
            photocell2_valid,photocell2_adc,photocell3_valid,photocell3_adc,
            sample_at,now);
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
                photocell2_adc,photocell3_valid,photocell3_adc,
                &targeted_matches)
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
        if((priority_profile==7u||priority_profile==8u)&&
           !light_trigger_enabled(priority_profile)) {
            if(guard.candidate==priority_profile)guard.candidate=0u;
            return;
        }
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
                photocell2_adc,photocell3_valid,photocell3_adc,
                &whisper_matches)
            :unique_match(lux,lux1_tenths,lux2_tenths,dual,&whisper_matches);
        bool repeat_during_new=vm->route_id==GUARD_ROUTE_WHISPER&&
            light_trigger_enabled(8u)&&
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
            photocell2_adc,photocell3_valid,photocell3_adc,&matches)
        :unique_match(lux,lux1_tenths,lux2_tenths,false,&matches);
    if(matches==1u&&match&&!light_trigger_enabled(match->id)) {
        if(guard.active==match->id)guard.active=0u;
        if(guard.candidate==match->id)guard.candidate=0u;
        return;
    }
    /* Before the first ordered stage, do not guess a profile from an
     * unresolved scene. Only count a continuous stream of distinct samples;
     * running macros, known candidates, or missing samples reset the window. */
    if(dual&&guard.triple_photocell_descriptor&&guard.stage==0u&&
       guard.watchdog_timeout_ms&&vm->status!=ABVM_STATUS_RUNNING&&
       vm->status!=ABVM_STATUS_PAUSED&&matches!=1u) {
        if(!guard.startup_unknown_tracking ||
           (uint32_t)(sample_at-guard.startup_unknown_last_sample)>
               guard.sensor_timeout_ms) {
            guard.startup_unknown_tracking=true;
            guard.startup_unknown_since=sample_at;
            guard.startup_unknown_last_sample=sample_at;
        } else if(sample_at!=guard.startup_unknown_last_sample) {
            guard.startup_unknown_last_sample=sample_at;
            if((uint32_t)(sample_at-guard.startup_unknown_since)>=
               guard.watchdog_timeout_ms) {
                guard.startup_unknown_tracking=false;
                trip_operator_watchdog(vm,now,0u,"startup-scene-unresolved");
                return;
            }
        }
    } else {
        guard.startup_unknown_tracking=false;
    }
    if (matches != 1u) {
        if (active && inside(active,lux,lux1_tenths,lux2_tenths,
                             dual,true)) {
            guard.candidate = 0u;
            guard.light_range_trip_samples=0u;
            guard.light_range_trip_sample_seen=false;
            return;
        }
    }
    if(dual&&matches==0u&&active&&
       guard.triple_photocell_descriptor&&
       guard.photocell_experiment) {
        if(guard.light_range_trip_sample_seen&&
           sample_at==guard.light_range_trip_last_sample_at)return;
        guard.light_range_trip_sample_seen=true;
        guard.light_range_trip_last_sample_at=sample_at;
        if(guard.light_range_trip_samples<
           GUARD_LIGHT_RANGE_TRIP_SAMPLES)
            ++guard.light_range_trip_samples;
        guard.candidate=0u;
        if(guard.light_range_trip_samples>=
           GUARD_LIGHT_RANGE_TRIP_SAMPLES)
            begin_light_range_recovery(vm,now);
        return;
    }
    guard.light_range_trip_samples=0u;
    guard.light_range_trip_sample_seen=false;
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
    observe_common(vm,lux_tenths,0u,0u,false,
        false,0u,false,0u,false,0u,now,now);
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
    guard_runtime_observe_pair_with_triple_photocells(vm,
        lux1_tenths,lux2_tenths,photocell1_valid,photocell1_adc,
        photocell2_valid,photocell2_adc,false,0u,now);
}
static void observe_pair_triple_at(AbvmVm *vm,
    uint32_t lux1_tenths,uint32_t lux2_tenths,
    bool photocell1_valid,uint16_t photocell1_adc,
    bool photocell2_valid,uint16_t photocell2_adc,
    bool photocell3_valid,uint16_t photocell3_adc,uint32_t now,
    uint32_t sample_at) {
    uint32_t mean_tenths=(uint32_t)(((uint64_t)lux1_tenths+
                                     lux2_tenths+1u)/2u);
    guard.last_pair_valid=true;
    guard.last_lux1_tenths=lux1_tenths;
    guard.last_lux2_tenths=lux2_tenths;
    guard.last_difference_tenths=(int32_t)((int64_t)lux2_tenths-
                                           (int64_t)lux1_tenths);
    observe_common(vm,mean_tenths,lux1_tenths,lux2_tenths,true,
                    photocell1_valid,photocell1_adc,
                    photocell2_valid,photocell2_adc,
                    photocell3_valid,photocell3_adc,now,sample_at);
}
void guard_runtime_observe_pair_with_triple_photocells(AbvmVm *vm,
    uint32_t lux1_tenths,uint32_t lux2_tenths,
    bool photocell1_valid,uint16_t photocell1_adc,
    bool photocell2_valid,uint16_t photocell2_adc,
    bool photocell3_valid,uint16_t photocell3_adc,uint32_t now) {
    observe_pair_triple_at(vm,lux1_tenths,lux2_tenths,
        photocell1_valid,photocell1_adc,photocell2_valid,photocell2_adc,
        photocell3_valid,photocell3_adc,now,now);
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
uint8_t guard_runtime_missing_calibration_profile(void) {
    return guard.missing_calibration_profile;
}
bool guard_runtime_light_range_recovery_pending(void) {
    return guard.light_range_recovery;
}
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
    profile->low=low_tenths;profile->high=high_tenths;
    optical_epoch_advance(&guard_calibration_epoch);return true;
}

