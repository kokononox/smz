/* The joint classifier is host-test-only until the five-second recovery and
 * persistence paths have been reconciled with its decision semantics. Block a
 * full Alpha firmware build with the experimental flag rather than ship an
 * unsafe hybrid of joint classification and independent auto-recovery. */
#if defined(ABVM_ALPHA_MODE) && ABVM_ALPHA_MODE && \
    defined(ABVM_ALPHA_JOINT_EXPERIMENT) && ABVM_ALPHA_JOINT_EXPERIMENT
#error "Joint Alpha experimental recovery is not integrated; firmware build blocked"
#endif
/* Deliberately separate host-only recovery experiments from firmware builds.
 * Never define these lab switches in a device build. The existing joint-build
 * gate above remains active even if ABVM_HOST_ONLY_TEST is defined. */
#if defined(ABVM_ALPHA_JOINT_RECOVERY_LAB) && ABVM_ALPHA_JOINT_RECOVERY_LAB && \
    (!defined(ABVM_HOST_ONLY_TEST) || !ABVM_HOST_ONLY_TEST)
#error "Joint recovery lab is restricted to host tests"
#endif
#ifndef ABVM_ALPHA_JOINT_RECOVERY_LAB
#define ABVM_ALPHA_JOINT_RECOVERY_LAB 0
#endif
#include "calibration_runtime.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "arm_uart_mouse.h"
#include "hid_keyboard.h"
#include "calibration_store.h"
#include "guard_runtime.h"
#include "light_sensor.h"
#include "light_range_fit.h"
#include "photocell_sensor.h"
#include "alpha_independent_sensor.h"

#define LIGHT_SAMPLE_MS 5000u
#define SOUND_SAMPLE_MS 250u
#define SOUND_SILENCE_MS 3000u
#define SOUND_TARGET_MS 30000u
#define SOUND_MIN_SEPARATION 12u
#define SOUND_MINIMUM_MS 20u
#define LIGHT_PROFILE_COUNT 9u
#define SOUND_PROFILE_COUNT 3u
#define DRIFT_CAPTURE_MS 2000u
#define DRIFT_MIN_SAMPLES 8u
#define DRIFT_MAX_SAMPLES 32u
#define DRIFT_PERSIST_RETRY_MS 5000u
#define ALPHA_CAL_NOISE_FLOOR_TENTHS 20u
#define ALPHA_CAL_MAX_NOISE_PERCENT 25u
#define ALPHA_RECOVERY_SPREAD_MULTIPLIER 2u
#define PHOTO_INITIAL_TOLERANCE 150u
#define PHOTO_INITIAL_MAX_MAD 12u
#define PHOTO_INITIAL_MAX_P80 30u
#define PHOTO_LEARN_MAX_STEP 8
#define AXIS_LEARN_MAX_STEP 10
#ifndef ABVM_ALPHA_MODE
#define ABVM_ALPHA_MODE 0
#endif
/*
 * Persistent profile IDs stay ABI-stable. The physical calibration selector
 * has its own user-facing order so the four classifiers after Game are:
 * Targeted New, Targeted Repeat, Whisper New, Whisper Repeat.
 */
static const uint8_t LIGHT_CALIBRATION_ORDER[LIGHT_PROFILE_COUNT] = {
    1u, 2u, 3u, 4u, 5u, 6u, 9u, 7u, 8u
};

typedef enum Phase { PHASE_READY,PHASE_LIGHT_SAMPLE,
    PHASE_SOUND_SILENCE,PHASE_SOUND_TARGET,PHASE_SOUND_COMPLETE } Phase;
typedef struct CalibrationState {
    CalibrationMode mode; Phase phase; uint8_t profile; uint8_t light_slot;
    bool dual_sensor;
    uint32_t phase_started;
    uint16_t silence_peak,sound_peak;
    char event[512]; bool event_pending;
} CalibrationState;
static CalibrationState cal;
typedef struct DualDriftState {
    bool active;
    uint8_t profile;
    uint32_t started_at;
    uint32_t last_primary_at;
    uint32_t last_secondary_at;
    uint8_t count;
    uint32_t means[DRIFT_MAX_SAMPLES];
    int32_t differences[DRIFT_MAX_SAMPLES];
} DualDriftState;
static DualDriftState drift;
static uint16_t drift_pending_mask;
static bool drift_persist_attempted;
static uint32_t drift_last_persist_at;
typedef struct AdaptiveCapture {
    bool active;
    uint8_t profile;
    uint8_t count;
    uint32_t started_at;
    uint32_t last_at[4];
    uint32_t lux1[DRIFT_MAX_SAMPLES];
    uint32_t lux2[DRIFT_MAX_SAMPLES];
    uint16_t photocell1[DRIFT_MAX_SAMPLES];
    uint16_t photocell2[DRIFT_MAX_SAMPLES];
} AdaptiveCapture;
static AdaptiveCapture photocell_learning;
static AdaptiveCapture primary_learning;
static AdaptiveCapture secondary_learning;
static uint16_t photocell_pending_mask;
static bool photocell_persist_attempted;
static uint32_t photocell_last_persist_at;
static uint16_t alpha_primary_recovery_latch;
static uint16_t alpha_secondary_recovery_latch;
static AlphaRecovery alpha_primary_recovery;
static AlphaRecovery alpha_secondary_recovery;
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
/* Host-only experiment: hold the accepted candidate in RAM until Guard has
 * stopped. The device build remains blocked until real flash-safe integration
 * and hardware tests exist. */
static bool alpha_recovery_store_pending;
static uint8_t alpha_recovery_store_profile;
static bool alpha_recovery_store_secondary;
static uint32_t alpha_recovery_store_center;
#endif
static bool alpha_last_pair_valid;
static uint32_t alpha_last_primary_at;
static uint32_t alpha_last_secondary_at;
static uint16_t alpha_pending_primary_mask;
static uint16_t alpha_pending_secondary_mask;
static bool alpha_persist_attempted;
static uint32_t alpha_last_persist_at;
static const AbvmVm *runtime_vm;
static void emit(const char *format,...);
static uint8_t light_stage(void);

#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
bool calibration_runtime_alpha_recovery_persistence_pending(void) {
    return alpha_recovery_store_pending;
}
#endif

static void reset_drift_capture(void) {
    memset(&drift, 0, sizeof(drift));
}
static void reset_adaptive_capture(AdaptiveCapture *capture) {
    memset(capture, 0, sizeof(*capture));
}

static void sort_u32(uint32_t *values, uint8_t count) {
    for (uint8_t i = 1u; i < count; ++i) {
        uint32_t value = values[i];
        uint8_t j = i;
        while (j > 0u && values[j - 1u] > value) {
            values[j] = values[j - 1u];
            --j;
        }
        values[j] = value;
    }
}

static void sort_i32(int32_t *values, uint8_t count) {
    for (uint8_t i = 1u; i < count; ++i) {
        int32_t value = values[i];
        uint8_t j = i;
        while (j > 0u && values[j - 1u] > value) {
            values[j] = values[j - 1u];
            --j;
        }
        values[j] = value;
    }
}

static uint32_t median_u32(uint32_t *values, uint8_t count) {
    sort_u32(values, count);
    if ((count & 1u) != 0u) return values[count / 2u];
    return values[count / 2u - 1u] / 2u + values[count / 2u] / 2u
           + ((values[count / 2u - 1u] & 1u) &&
              (values[count / 2u] & 1u) ? 1u : 0u);
}

static int32_t median_i32(int32_t *values, uint8_t count) {
    sort_i32(values, count);
    if ((count & 1u) != 0u) return values[count / 2u];
    int64_t sum = (int64_t)values[count / 2u - 1u] + values[count / 2u];
    return (int32_t)(sum >= 0 ? (sum + 1) / 2 : (sum - 1) / 2);
}

static uint32_t median_abs_u32_deviation(const uint32_t *values, uint8_t count,
                                         uint32_t center) {
    uint32_t deviations[DRIFT_MAX_SAMPLES];
    for (uint8_t i = 0u; i < count; ++i)
        deviations[i] = values[i] > center ? values[i] - center : center - values[i];
    return median_u32(deviations, count);
}

static uint32_t median_abs_i32_deviation(const int32_t *values, uint8_t count,
                                         int32_t center) {
    uint32_t deviations[DRIFT_MAX_SAMPLES];
    for (uint8_t i = 0u; i < count; ++i) {
        int64_t delta = (int64_t)values[i] - center;
        deviations[i] = (uint32_t)(delta < 0 ? -delta : delta);
    }
    return median_u32(deviations, count);
}

static uint32_t percentile_80_abs_u32_deviation(const uint32_t *values,
                                                 uint8_t count,
                                                 uint32_t center) {
    uint32_t deviations[DRIFT_MAX_SAMPLES];
    for (uint8_t i = 0u; i < count; ++i)
        deviations[i] = values[i] > center ? values[i] - center : center - values[i];
    sort_u32(deviations, count);
    uint8_t rank = (uint8_t)(((uint16_t)count * 4u + 4u) / 5u);
    return deviations[rank - 1u];
}

static uint32_t percentile_80_abs_i32_deviation(const int32_t *values,
                                                 uint8_t count,
                                                 int32_t center) {
    uint32_t deviations[DRIFT_MAX_SAMPLES];
    for (uint8_t i = 0u; i < count; ++i) {
        int64_t delta = (int64_t)values[i] - center;
        deviations[i] = (uint32_t)(delta < 0 ? -delta : delta);
    }
    sort_u32(deviations, count);
    uint8_t rank = (uint8_t)(((uint16_t)count * 4u + 4u) / 5u);
    return deviations[rank - 1u];
}

static int32_t quarter_delta(int64_t delta) {
    if (delta >= 0) return (int32_t)((delta + 2) / 4);
    return (int32_t)-(((-delta) + 2) / 4);
}

static int32_t clamp_i32(int32_t value, int32_t low, int32_t high) {
    if (value < low) return low;
    if (value > high) return high;
    return value;
}

static void apply_drift_capture(void) {
    if (drift.count < DRIFT_MIN_SAMPLES ||
        !guard_runtime_running() || guard_runtime_paused() ||
        guard_runtime_active_profile() != drift.profile)
        return;

    uint32_t means[DRIFT_MAX_SAMPLES];
    int32_t differences[DRIFT_MAX_SAMPLES];
    memcpy(means, drift.means, (size_t)drift.count * sizeof(means[0]));
    memcpy(differences, drift.differences,
           (size_t)drift.count * sizeof(differences[0]));
    uint32_t observed_mean = median_u32(means, drift.count);
    int32_t observed_difference = median_i32(differences, drift.count);

    uint32_t current_mean, mean_tolerance;
    int32_t current_difference;
    uint32_t difference_tolerance;
    if (!guard_runtime_get_profile_pair_calibration(drift.profile,
            &current_mean, &mean_tolerance, &current_difference,
            &difference_tolerance))
        return;

    /* Reject noisy two-second windows rather than allowing a transient to pull
     * the classifier. Tolerances remain fixed; only centers can drift. */
    uint32_t mean_mad = median_abs_u32_deviation(
        drift.means, drift.count, observed_mean);
    uint32_t difference_mad = median_abs_i32_deviation(
        drift.differences, drift.count, observed_difference);
    if ((uint64_t)mean_mad * 6u > mean_tolerance ||
        (uint64_t)difference_mad * 6u > difference_tolerance ||
        percentile_80_abs_u32_deviation(
            drift.means, drift.count, observed_mean) > mean_tolerance / 2u ||
        percentile_80_abs_i32_deviation(
            drift.differences, drift.count, observed_difference) >
                difference_tolerance / 2u)
        return;

    int32_t mean_step = clamp_i32(
        quarter_delta((int64_t)observed_mean - current_mean), -10, 10);
    int32_t difference_step = clamp_i32(
        quarter_delta((int64_t)observed_difference - current_difference),
        -5, 5);
    if (mean_step == 0 && difference_step == 0) return;

    int64_t next_mean = (int64_t)current_mean + mean_step;
    int64_t next_difference = (int64_t)current_difference + difference_step;
    if (next_mean < 0 || next_mean > 20000000 ||
        next_difference < -10000000 || next_difference > 10000000)
        return;
    if (!guard_runtime_validate_profile_pair_center(drift.profile,
            (uint32_t)next_mean, (int32_t)next_difference))
        return;
    if (!guard_runtime_set_profile_pair_centers(drift.profile,
            (uint32_t)next_mean, (int32_t)next_difference))
        return;
    drift_pending_mask |= (uint16_t)(1u << (drift.profile - 1u));
}

static uint16_t median_u16_samples(const uint16_t *samples,uint8_t count) {
    uint32_t values[DRIFT_MAX_SAMPLES];
    for(uint8_t i=0u;i<count;++i)values[i]=samples[i];
    return (uint16_t)median_u32(values,count);
}

static bool stable_photocell_samples(const uint16_t *samples,uint8_t count,
    uint16_t center,uint16_t tolerance,bool calibrated) {
    uint32_t values[DRIFT_MAX_SAMPLES];
    for(uint8_t i=0u;i<count;++i)values[i]=samples[i];
    uint32_t mad=median_abs_u32_deviation(values,count,center);
    uint32_t p80=percentile_80_abs_u32_deviation(values,count,center);
    uint32_t mad_limit=calibrated?tolerance/6u:PHOTO_INITIAL_MAX_MAD;
    uint32_t p80_limit=calibrated?tolerance/2u:PHOTO_INITIAL_MAX_P80;
    if(calibrated&&p80_limit>40u)p80_limit=40u;
    if(!mad_limit)mad_limit=1u;
    return mad<=mad_limit&&p80<=p80_limit;
}

static bool stable_light_axis(const uint32_t *samples,uint8_t count,
                              uint32_t radius) {
    uint32_t values[DRIFT_MAX_SAMPLES];
    memcpy(values,samples,(size_t)count*sizeof(values[0]));
    uint32_t center=median_u32(values,count);
    uint32_t mad=median_abs_u32_deviation(samples,count,center);
    uint32_t p80=percentile_80_abs_u32_deviation(samples,count,center);
    uint32_t mad_limit=radius/6u;
    uint32_t p80_limit=radius/2u;
    if(!mad_limit)mad_limit=1u;
    if(!p80_limit)p80_limit=1u;
    return mad<=mad_limit&&p80<=p80_limit;
}

static void apply_photocell_capture(const AdaptiveCapture *capture) {
    if(capture->count<DRIFT_MIN_SAMPLES||!guard_runtime_running()||
       guard_runtime_paused()||guard_runtime_active_profile()!=capture->profile)
        return;
    uint32_t lux1_values[DRIFT_MAX_SAMPLES],lux2_values[DRIFT_MAX_SAMPLES];
    memcpy(lux1_values,capture->lux1,
           (size_t)capture->count*sizeof(lux1_values[0]));
    memcpy(lux2_values,capture->lux2,
           (size_t)capture->count*sizeof(lux2_values[0]));
    uint32_t observed_lux1=median_u32(lux1_values,capture->count);
    uint32_t observed_lux2=median_u32(lux2_values,capture->count);
    if(!guard_runtime_profile_matches_pair(capture->profile,
           observed_lux1,observed_lux2))
        return;

    uint16_t observed1=median_u16_samples(capture->photocell1,capture->count);
    uint16_t observed2=median_u16_samples(capture->photocell2,capture->count);
    uint16_t current1,tolerance1,current2,tolerance2;
    bool calibrated1=false,calibrated2=false;
    if(!guard_runtime_get_profile_photocell_calibration(capture->profile,
            &current1,&tolerance1,&calibrated1)||
       !guard_runtime_get_profile_photocell2_calibration(capture->profile,
            &current2,&tolerance2,&calibrated2))
        return;
    if(!stable_photocell_samples(capture->photocell1,capture->count,
            observed1,tolerance1,calibrated1)||
       !stable_photocell_samples(capture->photocell2,capture->count,
            observed2,tolerance2,calibrated2))
        return;

    if(!calibrated1)tolerance1=PHOTO_INITIAL_TOLERANCE;
    if(!calibrated2)tolerance2=PHOTO_INITIAL_TOLERANCE;
    uint16_t next1=observed1,next2=observed2;
    if(calibrated1) {
        int32_t step=clamp_i32(quarter_delta((int64_t)observed1-current1),
                               -PHOTO_LEARN_MAX_STEP,PHOTO_LEARN_MAX_STEP);
        next1=(uint16_t)((int32_t)current1+step);
    }
    if(calibrated2) {
        int32_t step=clamp_i32(quarter_delta((int64_t)observed2-current2),
                               -PHOTO_LEARN_MAX_STEP,PHOTO_LEARN_MAX_STEP);
        next2=(uint16_t)((int32_t)current2+step);
    }
    if(next1==current1&&next2==current2&&calibrated1&&calibrated2)return;

    uint16_t centers1[LIGHT_PROFILE_COUNT]={0};
    uint16_t tolerances1[LIGHT_PROFILE_COUNT]={0};
    uint16_t centers2[LIGHT_PROFILE_COUNT]={0};
    uint16_t tolerances2[LIGHT_PROFILE_COUNT]={0};
    uint8_t index=(uint8_t)(capture->profile-1u);
    centers1[index]=next1;tolerances1[index]=tolerance1;
    centers2[index]=next2;tolerances2[index]=tolerance2;
    uint16_t mask=(uint16_t)(1u<<index);
    if(!guard_runtime_set_profile_photocell_pair_calibrations_mask(mask,
            centers1,tolerances1,centers2,tolerances2))
        return;
    photocell_pending_mask|=mask;
}

static void apply_axis_recovery_capture(const AdaptiveCapture *capture,
                                       bool secondary_recovery) {
    if(capture->count<DRIFT_MIN_SAMPLES||!guard_runtime_running()||
       guard_runtime_paused()||guard_runtime_active_profile()!=capture->profile)
        return;

    uint32_t lux1_values[DRIFT_MAX_SAMPLES],lux2_values[DRIFT_MAX_SAMPLES];
    memcpy(lux1_values,capture->lux1,
           (size_t)capture->count*sizeof(lux1_values[0]));
    memcpy(lux2_values,capture->lux2,
           (size_t)capture->count*sizeof(lux2_values[0]));
    uint32_t observed1=median_u32(lux1_values,capture->count);
    uint32_t observed2=median_u32(lux2_values,capture->count);
    uint16_t photo1=median_u16_samples(capture->photocell1,capture->count);
    uint16_t photo2=median_u16_samples(capture->photocell2,capture->count);
    if((secondary_recovery
            ? guard_runtime_unique_primary_profile(observed1)!=capture->profile
            : guard_runtime_unique_primary_profile(observed1)!=0u)||
       (secondary_recovery
            ? guard_runtime_unique_secondary_profile(observed2)!=0u
            : guard_runtime_unique_secondary_profile(observed2)!=capture->profile)||
       !guard_runtime_profile_matches_photocells(capture->profile,photo1,photo2))
        return;

    uint32_t current_mean,mean_tolerance;
    int32_t current_difference;
    uint32_t difference_tolerance;
    if(!guard_runtime_get_profile_pair_calibration(capture->profile,
            &current_mean,&mean_tolerance,&current_difference,
            &difference_tolerance))
        return;
    uint64_t radius64=((uint64_t)mean_tolerance+difference_tolerance+1u)/2u+1u;
    if(radius64>UINT32_MAX)return;
    uint32_t radius=(uint32_t)radius64;
    if(!stable_light_axis(capture->lux1,capture->count,radius)||
       !stable_light_axis(capture->lux2,capture->count,radius))
        return;

    int64_t current1_twice=(int64_t)current_mean-current_difference;
    int64_t current2_twice=(int64_t)current_mean+current_difference;
    if(current1_twice<0||current2_twice<0)return;
    int64_t current1=(current1_twice+1)/2;
    int64_t current2=(current2_twice+1)/2;
    int64_t current_selected=secondary_recovery?current2:current1;
    uint32_t observed_selected=secondary_recovery?observed2:observed1;
    int32_t step=clamp_i32(quarter_delta(
                               (int64_t)observed_selected-current_selected),
                           -AXIS_LEARN_MAX_STEP,AXIS_LEARN_MAX_STEP);
    if(!step)return;
    int64_t next1=secondary_recovery?current1:current1+step;
    int64_t next2=secondary_recovery?current2+step:current2;
    int64_t next_mean=next1+next2;
    int64_t next_difference=next2-next1;
    if(next1<0||next1>10000000||next2<0||next2>10000000||
       next_mean<0||next_mean>20000000||
       next_difference<-10000000||next_difference>10000000)
        return;

    uint32_t means[LIGHT_PROFILE_COUNT];
    uint32_t mean_tolerances[LIGHT_PROFILE_COUNT];
    int32_t differences[LIGHT_PROFILE_COUNT];
    uint32_t difference_tolerances[LIGHT_PROFILE_COUNT];
    for(uint8_t i=0u;i<LIGHT_PROFILE_COUNT;++i)
        if(!guard_runtime_get_profile_pair_calibration((uint8_t)(i+1u),
                &means[i],&mean_tolerances[i],&differences[i],
                &difference_tolerances[i]))
            return;
    uint8_t index=(uint8_t)(capture->profile-1u);
    means[index]=(uint32_t)next_mean;
    differences[index]=(int32_t)next_difference;
    uint16_t mask=(uint16_t)(1u<<index);
    uint16_t calibrated_mask=(uint16_t)(
        guard_runtime_dual_calibration_mask()|mask);
    if(!guard_runtime_validate_profile_pair_calibration_values_mask(
            calibrated_mask,means,mean_tolerances,differences,
            difference_tolerances)||
       !guard_runtime_set_profile_pair_calibrations_mask(mask,means,
            mean_tolerances,differences,difference_tolerances))
        return;
    drift_pending_mask|=mask;
}

static bool read_alpha_calibration_arrays(
    uint16_t *mask1,uint32_t centers1[LIGHT_PROFILE_COUNT],
    uint32_t tolerances1[LIGHT_PROFILE_COUNT],uint16_t *mask2,
    uint32_t centers2[LIGHT_PROFILE_COUNT],
    uint32_t tolerances2[LIGHT_PROFILE_COUNT]) {
    if(!mask1||!mask2||!centers1||!tolerances1||!centers2||!tolerances2)
        return false;
    *mask1=guard_runtime_independent_calibration_mask(false);
    *mask2=guard_runtime_independent_calibration_mask(true);
    memset(centers1,0,sizeof(uint32_t)*LIGHT_PROFILE_COUNT);
    memset(tolerances1,0,sizeof(uint32_t)*LIGHT_PROFILE_COUNT);
    memset(centers2,0,sizeof(uint32_t)*LIGHT_PROFILE_COUNT);
    memset(tolerances2,0,sizeof(uint32_t)*LIGHT_PROFILE_COUNT);
    for(uint8_t id=1u;id<=LIGHT_PROFILE_COUNT;++id) {
        uint8_t i=(uint8_t)(id-1u);
        bool calibrated=false;
        if(!guard_runtime_get_profile_independent_calibration(
                id,false,&centers1[i],&tolerances1[i],&calibrated))
            return false;
        if(!calibrated)*mask1&=(uint16_t)~(1u<<i);
        calibrated=false;
        if(!guard_runtime_get_profile_independent_calibration(
                id,true,&centers2[i],&tolerances2[i],&calibrated))
            return false;
        if(!calibrated)*mask2&=(uint16_t)~(1u<<i);
    }
    return true;
}

#if defined(ABVM_ALPHA_PERSISTED_ANCHOR_LAB) && ABVM_ALPHA_PERSISTED_ANCHOR_LAB
#if !defined(ABVM_HOST_ONLY_TEST) || !ABVM_HOST_ONLY_TEST || !defined(ABVM_ALPHA_ANCHOR_POLICY_LAB) || !ABVM_ALPHA_ANCHOR_POLICY_LAB || !defined(ABVM_ALPHA_ANCHOR_STORE_LAB) || !ABVM_ALPHA_ANCHOR_STORE_LAB
#error "Persisted anchor integration requires all host-only lab flags"
#endif
#endif
#if defined(ABVM_ALPHA_ANCHOR_POLICY_LAB) && ABVM_ALPHA_ANCHOR_POLICY_LAB
#if !defined(ABVM_HOST_ONLY_TEST) || !ABVM_HOST_ONLY_TEST
#error "Anchor lab is host-only"
#endif
static uint32_t lab_original[2][LIGHT_PROFILE_COUNT];
static uint16_t lab_mask[2];
void alpha_anchor_lab_set(uint8_t p,bool secondary,uint32_t c) {
 if(p<1u||p>LIGHT_PROFILE_COUNT||c>10000000u)return;
 unsigned a=secondary?1u:0u, i=p-1u; lab_original[a][i]=c; lab_mask[a]|=(uint16_t)(1u<<i);
}
static bool alpha_anchor_lab_allow(uint8_t p,bool secondary,uint32_t c) {
#if defined(ABVM_ALPHA_PERSISTED_ANCHOR_LAB) && ABVM_ALPHA_PERSISTED_ANCHOR_LAB
 uint32_t o;
 if(!alpha_anchor_store_get(p,secondary,&o))return false;
#else
 unsigned a=secondary?1u:0u, i=p-1u;
 if(!(lab_mask[a]&(1u<<i)))return false;
 uint32_t o=lab_original[a][i];
#endif
 return (c>o?c-o:o-c)<=100u;
}
#endif
static bool set_alpha_sensor_center(uint8_t profile,bool secondary,
                                    uint32_t center) {
    if(profile<1u||profile>LIGHT_PROFILE_COUNT||center>10000000u)
        return false;
#if defined(ABVM_ALPHA_ANCHOR_POLICY_LAB) && ABVM_ALPHA_ANCHOR_POLICY_LAB
    if(!alpha_anchor_lab_allow(profile,secondary,center)) {
        /* Persist the affected position before handing the fault to Guard.
         * The main-loop interlock handler repeats this idempotently for real
         * runtime sensor faults; this path keeps the anchor experiment's
         * reboot test tied to the same flash latch. */
        (void)calibration_store_recal_required_mark(profile);
#if defined(ABVM_ALPHA_RECAL_INTERLOCK_LAB) && ABVM_ALPHA_RECAL_INTERLOCK_LAB
        guard_runtime_lab_anchor_rejected(profile);
#endif
        return false;
    }
#endif
    uint16_t mask1,mask2;
    uint32_t centers1[LIGHT_PROFILE_COUNT],tolerances1[LIGHT_PROFILE_COUNT];
    uint32_t centers2[LIGHT_PROFILE_COUNT],tolerances2[LIGHT_PROFILE_COUNT];
    if(!read_alpha_calibration_arrays(&mask1,centers1,tolerances1,&mask2,
                                      centers2,tolerances2))
        return false;
    uint8_t index=(uint8_t)(profile-1u);
    uint16_t bit=(uint16_t)(1u<<index);
    if(secondary) {
        if(!(mask2&bit))return false;
        centers2[index]=center;
    } else {
        if(!(mask1&bit))return false;
        centers1[index]=center;
    }
    if(!guard_runtime_validate_independent_calibrations_mask(
            mask1,centers1,tolerances1,mask2,centers2,tolerances2))
        return false;
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
    if(alpha_recovery_store_pending&&
       (alpha_recovery_store_profile!=profile||
        alpha_recovery_store_secondary!=secondary))return false;
    if(!guard_runtime_set_independent_calibrations_mask(
            mask1,centers1,tolerances1,mask2,centers2,tolerances2))return false;
    alpha_recovery_store_pending=true;
    alpha_recovery_store_profile=profile;
    alpha_recovery_store_secondary=secondary;
    alpha_recovery_store_center=center;
#else
    if(!guard_runtime_set_independent_calibrations_mask(
            mask1,centers1,tolerances1,mask2,centers2,tolerances2))return false;
    if(secondary)alpha_pending_secondary_mask|=bit;
    else alpha_pending_primary_mask|=bit;
#endif
    return true;
}

static void collect_alpha_axis_recovery_inner(uint32_t now) {
    if(!guard_runtime_running()||guard_runtime_paused()||
#if !ABVM_ALPHA_JOINT_RECOVERY_LAB
       guard_runtime_independent_calibration_mask(false)!=0x01ffu||
       guard_runtime_independent_calibration_mask(true)!=0x01ffu||
#endif
       !guard_runtime_dual_sensor_enabled()||cal.mode!=CAL_MODE_NONE||
       light_sensor_calibration_active()) {
        alpha_recovery_reset(&alpha_primary_recovery);
        alpha_recovery_reset(&alpha_secondary_recovery);
        alpha_primary_recovery_latch=0u;
        alpha_secondary_recovery_latch=0u;
        alpha_last_pair_valid=false;
        return;
    }
    uint8_t profile=guard_runtime_active_profile();
    if(profile<1u||profile>LIGHT_PROFILE_COUNT) {
        alpha_recovery_reset(&alpha_primary_recovery);
        alpha_recovery_reset(&alpha_secondary_recovery);
        alpha_last_pair_valid=false;
        return;
    }
#if ABVM_ALPHA_JOINT_RECOVERY_LAB
    uint16_t active_bit=(uint16_t)(1u<<(profile-1u));
    uint16_t primary_cal=guard_runtime_independent_calibration_mask(false);
    uint16_t secondary_cal=guard_runtime_independent_calibration_mask(true);
    /* Match the joint Guard: incomplete rows cannot support a decision. */
    if(!primary_cal||primary_cal!=secondary_cal||
       !(primary_cal&active_bit)) {
        alpha_recovery_reset(&alpha_primary_recovery);
        alpha_recovery_reset(&alpha_secondary_recovery);
        alpha_last_pair_valid=false;
        return;
    }
#endif
    if(alpha_primary_recovery.active&&
       alpha_primary_recovery.profile!=profile)
        alpha_recovery_reset(&alpha_primary_recovery);
    if(alpha_secondary_recovery.active&&
       alpha_secondary_recovery.profile!=profile)
        alpha_recovery_reset(&alpha_secondary_recovery);
    LightSensorSnapshot light;
    if(!light_sensor_latest_pair(&light,now)||!light.primary_valid||
       !light.secondary_present||!light.secondary_valid||
       light.primary_age_ms>250u||light.secondary_age_ms>250u) {
        alpha_recovery_reset(&alpha_primary_recovery);
        alpha_recovery_reset(&alpha_secondary_recovery);
        alpha_last_pair_valid=false;
        return;
    }
    uint32_t skew=light.primary_age_ms>light.secondary_age_ms
        ?light.primary_age_ms-light.secondary_age_ms
        :light.secondary_age_ms-light.primary_age_ms;
    if(skew>250u||light.primary_lux_tenths>10000000u||
       light.secondary_lux_tenths>10000000u) {
        alpha_recovery_reset(&alpha_primary_recovery);
        alpha_recovery_reset(&alpha_secondary_recovery);
        alpha_last_pair_valid=false;
        return;
    }

    uint32_t primary_at=now-light.primary_age_ms;
    uint32_t secondary_at=now-light.secondary_age_ms;
#if ABVM_ALPHA_JOINT_RECOVERY_LAB
    /* A repeated single-axis reading is not a new pair. In a fast service
     * loop, wait until BOTH sensor timestamps advance; stale-age checks above
     * still reset the window if a sensor actually stops updating. */
    if(alpha_last_pair_valid&&(primary_at==alpha_last_primary_at||
       secondary_at==alpha_last_secondary_at))
        return;
#else
    if(alpha_last_pair_valid&&primary_at==alpha_last_primary_at&&
       secondary_at==alpha_last_secondary_at)
        return;
#endif
    alpha_last_pair_valid=true;
    alpha_last_primary_at=primary_at;
    alpha_last_secondary_at=secondary_at;

    uint16_t primary_mask=guard_runtime_independent_axis_matches(
        false,light.primary_lux_tenths);
    uint16_t secondary_mask=guard_runtime_independent_axis_matches(
        true,light.secondary_lux_tenths);
    uint8_t primary=alpha_unique(primary_mask);
    uint8_t secondary=alpha_unique(secondary_mask);
    uint16_t profile_bit=(uint16_t)(1u<<(profile-1u));
#if !ABVM_ALPHA_JOINT_RECOVERY_LAB
    if(primary==profile) {
        alpha_primary_recovery_latch&=(uint16_t)~profile_bit;
        alpha_recovery_reset(&alpha_primary_recovery);
    }
    if(secondary==profile) {
        alpha_secondary_recovery_latch&=(uint16_t)~profile_bit;
        alpha_recovery_reset(&alpha_secondary_recovery);
    }
#endif

    uint32_t sample_at=primary_at>secondary_at?primary_at:secondary_at;
#if ABVM_ALPHA_JOINT_RECOVERY_LAB
    /* HOST-ONLY experiment: the unaffected axis must uniquely identify the
     * active profile; neither axis may uniquely point at a different profile.
     * This remains an optical assumption, not proof of scene identity. */
    uint32_t c1=0u,c2=0u,t1=0u,t2=0u,new_center=0u;
    bool valid1=false,valid2=false;
    if(!guard_runtime_get_profile_independent_calibration(profile,false,&c1,&t1,&valid1) ||
       !guard_runtime_get_profile_independent_calibration(profile,true,&c2,&t2,&valid2) ||
       !valid1||!valid2||(primary&&primary!=profile)||
       (secondary&&secondary!=profile)) {
        alpha_recovery_reset(&alpha_primary_recovery);
        alpha_recovery_reset(&alpha_secondary_recovery);
        return;
    }
    uint64_t d1=light.primary_lux_tenths>c1?
        (uint64_t)light.primary_lux_tenths-c1:(uint64_t)c1-light.primary_lux_tenths;
    uint64_t d2=light.secondary_lux_tenths>c2?
        (uint64_t)light.secondary_lux_tenths-c2:(uint64_t)c2-light.secondary_lux_tenths;
    if(d1<=t1)alpha_primary_recovery_latch&=(uint16_t)~profile_bit;
    if(d2<=t2)alpha_secondary_recovery_latch&=(uint16_t)~profile_bit;
    if(d1>t1 && d2<=t2 && secondary==profile &&
       (!primary||primary==profile) && !(alpha_primary_recovery_latch&profile_bit)) {
        uint32_t spread=t1>UINT32_MAX/ALPHA_RECOVERY_SPREAD_MULTIPLIER?
            UINT32_MAX:t1*ALPHA_RECOVERY_SPREAD_MULTIPLIER;
        if(alpha_recovery_sample(&alpha_primary_recovery,sample_at,profile,
              secondary_mask,0u,light.primary_lux_tenths,true,spread,&new_center)) {
            if(set_alpha_sensor_center(profile,false,new_center))
                alpha_primary_recovery_latch|=profile_bit;
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
            else guard_runtime_lab_anchor_rejected(profile);
#endif
        }
        alpha_recovery_reset(&alpha_secondary_recovery);
    } else if(d2>t2 && d1<=t1 && primary==profile &&
              (!secondary||secondary==profile) && !(alpha_secondary_recovery_latch&profile_bit)) {
        uint32_t spread=t2>UINT32_MAX/ALPHA_RECOVERY_SPREAD_MULTIPLIER?
            UINT32_MAX:t2*ALPHA_RECOVERY_SPREAD_MULTIPLIER;
        if(alpha_recovery_sample(&alpha_secondary_recovery,sample_at,profile,
              primary_mask,0u,light.secondary_lux_tenths,true,spread,&new_center)) {
            if(set_alpha_sensor_center(profile,true,new_center))
                alpha_secondary_recovery_latch|=profile_bit;
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
            else guard_runtime_lab_anchor_rejected(profile);
#endif
        }
        alpha_recovery_reset(&alpha_primary_recovery);
    } else {
        alpha_recovery_reset(&alpha_primary_recovery);
        alpha_recovery_reset(&alpha_secondary_recovery);
    }
    return;
#else
    uint32_t center=0u,tolerance=0u,new_center=0u;
    bool calibrated=false;
    if(primary==0u&&secondary==profile&&
       !(alpha_primary_recovery_latch&profile_bit)) {
        if(!guard_runtime_get_profile_independent_calibration(
                profile,false,&center,&tolerance,&calibrated)||!calibrated) {
            alpha_recovery_reset(&alpha_primary_recovery);
            return;
        }
        uint32_t spread=tolerance>UINT32_MAX/
            ALPHA_RECOVERY_SPREAD_MULTIPLIER?UINT32_MAX:
            tolerance*ALPHA_RECOVERY_SPREAD_MULTIPLIER;
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
        if(!lab_recovery_arm(profile,false))return;
#endif
        if(alpha_recovery_sample(&alpha_primary_recovery,sample_at,profile,
                secondary_mask,primary_mask,light.primary_lux_tenths,true,
                spread,&new_center)) {
            if(set_alpha_sensor_center(profile,false,new_center))
                alpha_primary_recovery_latch|=profile_bit;
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
            else lab_recovery_fail(profile);
#endif
        }
        alpha_recovery_reset(&alpha_secondary_recovery);
    } else if(secondary==0u&&primary==profile&&
              !(alpha_secondary_recovery_latch&profile_bit)) {
        if(!guard_runtime_get_profile_independent_calibration(
                profile,true,&center,&tolerance,&calibrated)||!calibrated) {
            alpha_recovery_reset(&alpha_secondary_recovery);
            return;
        }
        uint32_t spread=tolerance>UINT32_MAX/
            ALPHA_RECOVERY_SPREAD_MULTIPLIER?UINT32_MAX:
            tolerance*ALPHA_RECOVERY_SPREAD_MULTIPLIER;
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
        if(!lab_recovery_arm(profile,true))return;
#endif
        if(alpha_recovery_sample(&alpha_secondary_recovery,sample_at,profile,
                primary_mask,secondary_mask,light.secondary_lux_tenths,true,
                spread,&new_center)) {
            if(set_alpha_sensor_center(profile,true,new_center))
                alpha_secondary_recovery_latch|=profile_bit;
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
            else lab_recovery_fail(profile);
#endif
        }
        alpha_recovery_reset(&alpha_primary_recovery);
    } else {
        alpha_recovery_reset(&alpha_primary_recovery);
        alpha_recovery_reset(&alpha_secondary_recovery);
    }
#endif
}

static void collect_alpha_axis_recovery(uint32_t now) {
    collect_alpha_axis_recovery_inner(now);
}

static void capture_adaptive_window(AdaptiveCapture *capture,bool eligible,
    uint8_t profile,uint32_t now,const uint32_t timestamps[4],
    const LightSensorSnapshot *light,uint16_t photocell1,uint16_t photocell2,
    bool primary_recovery,bool secondary_recovery) {
    if(!eligible) {
        reset_adaptive_capture(capture);
        return;
    }
    if(!capture->active||capture->profile!=profile) {
        reset_adaptive_capture(capture);
        capture->active=true;
        capture->profile=profile;
        capture->started_at=now;
        return;
    }
    if((uint32_t)(now-capture->started_at)>=DRIFT_CAPTURE_MS) {
        if(primary_recovery)apply_axis_recovery_capture(capture,false);
        else if(secondary_recovery)
            apply_axis_recovery_capture(capture,true);
        else apply_photocell_capture(capture);
        reset_adaptive_capture(capture);
        return;
    }
    if(capture->count>=DRIFT_MAX_SAMPLES)return;
    for(uint8_t i=0u;i<4u;++i)
        if((int32_t)(timestamps[i]-capture->started_at)<0||
           (capture->count&&timestamps[i]==capture->last_at[i]))
            return;
    uint8_t index=capture->count++;
    capture->lux1[index]=light->primary_lux_tenths;
    capture->lux2[index]=light->secondary_lux_tenths;
    capture->photocell1[index]=photocell1;
    capture->photocell2[index]=photocell2;
    memcpy(capture->last_at,timestamps,sizeof(capture->last_at));
}

static void collect_supervised_learning(uint32_t now) {
    if(ABVM_ALPHA_MODE) {
        collect_alpha_axis_recovery(now);
        return;
    }
    if(!guard_runtime_running()||guard_runtime_paused()||
       !guard_runtime_dual_sensor_enabled()||
       !guard_runtime_photocell_enabled()||cal.mode!=CAL_MODE_NONE||
       light_sensor_calibration_active()) {
        reset_adaptive_capture(&photocell_learning);
        reset_adaptive_capture(&primary_learning);
        reset_adaptive_capture(&secondary_learning);
        return;
    }
    uint8_t profile=guard_runtime_active_profile();
    if(profile<1u||profile>LIGHT_PROFILE_COUNT||
       !guard_runtime_profile_pair_calibrated(profile)) {
        reset_adaptive_capture(&photocell_learning);
        reset_adaptive_capture(&primary_learning);
        reset_adaptive_capture(&secondary_learning);
        return;
    }
    LightSensorSnapshot light;
    uint16_t photocell1,photocell2;
    uint32_t millivolts,age1,age2;
    if(!light_sensor_latest_pair(&light,now)||!light.primary_valid||
       !light.secondary_present||!light.secondary_valid||
       light.primary_age_ms>1000u||light.secondary_age_ms>1000u||
       !photocell_sensor_latest(&photocell1,&millivolts,&age1,now)||
       !photocell_sensor_latest_second(&photocell2,&millivolts,&age2,now)||
       age1>1000u||age2>1000u) {
        reset_adaptive_capture(&photocell_learning);
        reset_adaptive_capture(&primary_learning);
        reset_adaptive_capture(&secondary_learning);
        return;
    }
    uint32_t ages[4]={light.primary_age_ms,light.secondary_age_ms,age1,age2};
    uint32_t min_age=ages[0],max_age=ages[0];
    for(uint8_t i=1u;i<4u;++i) {
        if(ages[i]<min_age)min_age=ages[i];
        if(ages[i]>max_age)max_age=ages[i];
    }
    if(max_age-min_age>250u||photocell1>4095u||photocell2>4095u||
       light.primary_lux_tenths>10000000u||
       light.secondary_lux_tenths>10000000u) {
        reset_adaptive_capture(&photocell_learning);
        reset_adaptive_capture(&primary_learning);
        reset_adaptive_capture(&secondary_learning);
        return;
    }
    uint32_t timestamps[4]={now-light.primary_age_ms,
        now-light.secondary_age_ms,now-age1,now-age2};
    bool pair_unique=guard_runtime_profile_matches_pair(profile,
        light.primary_lux_tenths,light.secondary_lux_tenths);
    uint8_t primary_unique=guard_runtime_unique_primary_profile(
        light.primary_lux_tenths);
    uint8_t secondary_unique=guard_runtime_unique_secondary_profile(
        light.secondary_lux_tenths);
    bool photocells_confirm=guard_runtime_profile_matches_photocells(
        profile,photocell1,photocell2);
    bool recover_primary=primary_unique==0u&&
        secondary_unique==profile&&photocells_confirm;
    bool recover_secondary=secondary_unique==0u&&
        primary_unique==profile&&photocells_confirm;
    capture_adaptive_window(&photocell_learning,pair_unique,profile,now,
        timestamps,&light,photocell1,photocell2,false,false);
    capture_adaptive_window(&primary_learning,recover_primary,profile,now,
        timestamps,&light,photocell1,photocell2,true,false);
    capture_adaptive_window(&secondary_learning,recover_secondary,profile,now,
        timestamps,&light,photocell1,photocell2,false,true);
}

static void collect_dual_drift(uint32_t now) {
    if(ABVM_ALPHA_MODE) {
        reset_drift_capture();
        return;
    }
    if (!guard_runtime_running() || guard_runtime_paused() ||
        !guard_runtime_dual_sensor_enabled() || cal.mode != CAL_MODE_NONE) {
        reset_drift_capture();
        return;
    }

    uint8_t profile = guard_runtime_active_profile();
    if (profile < 1u || profile > LIGHT_PROFILE_COUNT ||
        !guard_runtime_profile_pair_calibrated(profile)) {
        reset_drift_capture();
        return;
    }
    if (!drift.active || drift.profile != profile) {
        reset_drift_capture();
        drift.active = true;
        drift.profile = profile;
        drift.started_at = now;
        return;
    }

    if ((uint32_t)(now - drift.started_at) >= DRIFT_CAPTURE_MS) {
        apply_drift_capture();
        reset_drift_capture();
        return;
    }
    if (drift.count >= DRIFT_MAX_SAMPLES) return;

    LightSensorSnapshot snapshot;
    if (!light_sensor_latest_pair(&snapshot, now) ||
        !snapshot.primary_valid || !snapshot.secondary_present ||
        !snapshot.secondary_valid ||
        snapshot.primary_age_ms > 1000u || snapshot.secondary_age_ms > 1000u)
        return;
    uint32_t skew = snapshot.primary_age_ms > snapshot.secondary_age_ms
        ? snapshot.primary_age_ms - snapshot.secondary_age_ms
        : snapshot.secondary_age_ms - snapshot.primary_age_ms;
    if (skew > 250u) return;

    uint32_t primary_at = now - snapshot.primary_age_ms;
    uint32_t secondary_at = now - snapshot.secondary_age_ms;
    if ((int32_t)(primary_at - drift.started_at) < 0 ||
        (int32_t)(secondary_at - drift.started_at) < 0 ||
        (drift.count > 0u && primary_at == drift.last_primary_at &&
         secondary_at == drift.last_secondary_at))
        return;

    uint32_t lux1 = snapshot.primary_lux_tenths;
    uint32_t lux2 = snapshot.secondary_lux_tenths;
    if (lux1 > 10000000u || lux2 > 10000000u) return;
    /* The paired model must identify this profile, and each axis must also
     * point uniquely at it before both centers are allowed to drift together.
     * If only one axis is ambiguous, the supervised primary-only path below
     * can recover it using the other sensor and the two photocells. */
    if(!guard_runtime_profile_matches_pair(profile,lux1,lux2)||
       guard_runtime_unique_primary_profile(lux1)!=profile||
       guard_runtime_unique_secondary_profile(lux2)!=profile) {
        reset_drift_capture();
        return;
    }
    for (uint8_t i = 1u; i <= LIGHT_PROFILE_COUNT; ++i) {
        if (i != profile && guard_runtime_profile_pair_calibrated(i) &&
            guard_runtime_profile_matches_pair(i, lux1, lux2)) {
            reset_drift_capture();
            return;
        }
    }

    drift.means[drift.count] = lux1 + lux2;
    drift.differences[drift.count] = (int32_t)lux2 - (int32_t)lux1;
    drift.last_primary_at = primary_at;
    drift.last_secondary_at = secondary_at;
    ++drift.count;
}

static void persist_pending_drift(uint32_t now) {
    if(ABVM_ALPHA_MODE) {
        drift_pending_mask=0u;
        drift_persist_attempted=false;
        return;
    }
    if (!drift_pending_mask || guard_runtime_running() ||
        (drift_persist_attempted &&
         (uint32_t)(now - drift_last_persist_at) < DRIFT_PERSIST_RETRY_MS))
        return;
    uint32_t means[LIGHT_PROFILE_COUNT] = {0};
    uint32_t mean_tolerances[LIGHT_PROFILE_COUNT] = {0};
    int32_t differences[LIGHT_PROFILE_COUNT] = {0};
    uint32_t difference_tolerances[LIGHT_PROFILE_COUNT] = {0};
    for (uint8_t i = 0u; i < LIGHT_PROFILE_COUNT; ++i) {
        uint8_t id = (uint8_t)(i + 1u);
        if (!(drift_pending_mask & (uint16_t)(1u << i))) continue;
        if (!guard_runtime_get_profile_pair_calibration(id, &means[i],
                &mean_tolerances[i], &differences[i],
                &difference_tolerances[i]))
            return;
    }
    drift_persist_attempted = true;
    drift_last_persist_at = now;
    if (calibration_store_dual_light_sync(drift_pending_mask, means,
            mean_tolerances, differences, difference_tolerances)) {
        drift_pending_mask = 0u;
        drift_persist_attempted = false;
    }
}

static void persist_pending_alpha_centers(uint32_t now) {
    if(!ABVM_ALPHA_MODE||
       (!(alpha_pending_primary_mask|alpha_pending_secondary_mask)
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
        && !alpha_recovery_store_pending
#endif
       )||
       guard_runtime_running()||
       (alpha_persist_attempted&&
        (uint32_t)(now-alpha_last_persist_at)<DRIFT_PERSIST_RETRY_MS))
        return;
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
    /* In production this must be moved behind a real device-level quiescence
     * barrier. The lab waits for the VM and output drivers to be idle. */
    if(!runtime_vm||
       runtime_vm->status==ABVM_STATUS_RUNNING||
       runtime_vm->status==ABVM_STATUS_PAUSED||
       hid_keyboard_busy()||arm_uart_mouse_busy()||
       arm_uart_mouse_releasing())return;
    if(alpha_recovery_store_pending) {
        alpha_persist_attempted=true;
        alpha_last_persist_at=now;
        if(alpha_anchor_recovery_save(alpha_recovery_store_profile,
                alpha_recovery_store_secondary,alpha_recovery_store_center)) {
            alpha_recovery_store_pending=false;
            alpha_persist_attempted=false;
        }
        return;
    }
#endif
    if(!(alpha_pending_primary_mask|alpha_pending_secondary_mask))return;
    uint16_t mask1,mask2;
    uint32_t centers1[LIGHT_PROFILE_COUNT],tolerances1[LIGHT_PROFILE_COUNT];
    uint32_t centers2[LIGHT_PROFILE_COUNT],tolerances2[LIGHT_PROFILE_COUNT];
    if(!read_alpha_calibration_arrays(&mask1,centers1,tolerances1,&mask2,
                                      centers2,tolerances2)||
       (alpha_pending_primary_mask&~mask1)||
       (alpha_pending_secondary_mask&~mask2))
        return;
    alpha_persist_attempted=true;
    alpha_last_persist_at=now;
    if(calibration_store_independent_sync(alpha_pending_primary_mask,
            alpha_pending_secondary_mask,centers1,tolerances1,centers2,
            tolerances2)) {
        alpha_pending_primary_mask=0u;
        alpha_pending_secondary_mask=0u;
        alpha_persist_attempted=false;
    }
}

static bool save_alpha_independent_light(const LightCalibrationResult *result) {
    if(!result||!result->valid||!result->dual_sensor)return false;
    uint8_t selected=(uint8_t)(cal.profile-1u);
    uint32_t centers1[LIGHT_PROFILE_COUNT],tolerances1[LIGHT_PROFILE_COUNT];
    uint32_t centers2[LIGHT_PROFILE_COUNT],tolerances2[LIGHT_PROFILE_COUNT];
    uint16_t mask1,mask2;
    if(!read_alpha_calibration_arrays(&mask1,centers1,tolerances1,&mask2,
                                      centers2,tolerances2)) {
        emit("ERR|CAL|ALPHA-STATE|id=%s",
             guard_runtime_profile_name(cal.profile));
        return false;
    }

    uint32_t center1=result->average_primary_tenths;
    uint32_t center2=result->average_secondary_tenths;
    uint32_t tolerance1=result->automatic_primary_tolerance_tenths;
    uint32_t tolerance2=result->automatic_secondary_tolerance_tenths;
    uint32_t maximum1=(center1/100u)*ALPHA_CAL_MAX_NOISE_PERCENT+
        ((center1%100u)*ALPHA_CAL_MAX_NOISE_PERCENT)/100u;
    uint32_t maximum2=(center2/100u)*ALPHA_CAL_MAX_NOISE_PERCENT+
        ((center2%100u)*ALPHA_CAL_MAX_NOISE_PERCENT)/100u;
    if(maximum1<ALPHA_CAL_NOISE_FLOOR_TENTHS)
        maximum1=ALPHA_CAL_NOISE_FLOOR_TENTHS;
    if(maximum2<ALPHA_CAL_NOISE_FLOOR_TENTHS)
        maximum2=ALPHA_CAL_NOISE_FLOOR_TENTHS;
    if(tolerance1<ALPHA_CAL_NOISE_FLOOR_TENTHS)
        tolerance1=ALPHA_CAL_NOISE_FLOOR_TENTHS;
    if(tolerance2<ALPHA_CAL_NOISE_FLOOR_TENTHS)
        tolerance2=ALPHA_CAL_NOISE_FLOOR_TENTHS;
    if(center1>10000000u||center2>10000000u||
       tolerance1>maximum1||tolerance2>maximum2) {
        emit("ERR|CAL|ALPHA-NOISE|id=%s|tol1=%lu|limit1=%lu|tol2=%lu|limit2=%lu",
             guard_runtime_profile_name(cal.profile),
             (unsigned long)tolerance1,(unsigned long)maximum1,
             (unsigned long)tolerance2,(unsigned long)maximum2);
        return false;
    }

    uint16_t bit=(uint16_t)(1u<<selected);
    centers1[selected]=center1;
    tolerances1[selected]=tolerance1;
    centers2[selected]=center2;
    tolerances2[selected]=tolerance2;
    uint16_t update1=(uint16_t)(mask1|bit);
    uint16_t update2=(uint16_t)(mask2|bit);
    if(!guard_runtime_validate_independent_calibrations_mask(
            update1,centers1,tolerances1,update2,centers2,tolerances2)) {
        emit("ERR|CAL|ALPHA-FIT|id=%s|reason=out-of-range",
             guard_runtime_profile_name(cal.profile));
        return false;
    }
#if defined(ABVM_ALPHA_PERSISTED_ANCHOR_LAB) && ABVM_ALPHA_PERSISTED_ANCHOR_LAB
    if(!alpha_anchor_store_manual(cal.profile,center1,tolerance1,center2,tolerance2)) {
#else
    if(!calibration_store_independent_sync(bit,bit,centers1,tolerances1,
                                            centers2,tolerances2)) {
#endif
        emit("ERR|CAL|SAVE|kind=alpha-independent|id=%s",
             guard_runtime_profile_name(cal.profile));
        return false;
    }
    if(!guard_runtime_set_independent_calibrations_mask(
            update1,centers1,tolerances1,update2,centers2,tolerances2)) {
        emit("ERR|CAL|ALPHA-STATE|id=%s",
             guard_runtime_profile_name(cal.profile));
        return false;
    }
    if(!calibration_store_recal_required_clear(cal.profile)) {
        emit("ERR|CAL|RECAL-LATCH|SAVE|id=%s",
             guard_runtime_profile_name(cal.profile));
        return false;
    }
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
    if(alpha_recovery_store_pending&&
       alpha_recovery_store_profile==cal.profile) {
        alpha_recovery_store_pending=false;
        alpha_persist_attempted=false;
    }
#endif
#if defined(ABVM_ALPHA_RECAL_INTERLOCK_LAB) && ABVM_ALPHA_RECAL_INTERLOCK_LAB
    guard_runtime_lab_anchor_recalibrated(cal.profile);
#endif
    AlphaAxisProfile fit1[LIGHT_PROFILE_COUNT]={{0}},fit2[LIGHT_PROFILE_COUNT]={{0}};
    for(uint8_t i=0u;i<LIGHT_PROFILE_COUNT;i++) {
        fit1[i]=(AlphaAxisProfile){.center=centers1[i],.tolerance=tolerances1[i],
                                  .calibrated=(update1&(1u<<i))!=0u};
        fit2[i]=(AlphaAxisProfile){.center=centers2[i],.tolerance=tolerances2[i],
                                  .calibrated=(update2&(1u<<i))!=0u};
    }
    alpha_fit_axis(fit1);alpha_fit_axis(fit2);
    uint16_t constrained1=alpha_axis_constrained_mask(fit1);
    uint16_t constrained2=alpha_axis_constrained_mask(fit2);
    cal.phase=PHASE_READY;
    emit("EVT|CAL|mode=saved|kind=light|dual=1|alpha=independent|stage=%u|count=%u|profile=%u|id=%s|lux1=%lu.%lu|tol1=%lu|lux2=%lu.%lu|tol2=%lu|samples=%lu|revision=%lu|separation-warning1=%03X|separation-warning2=%03X",
         light_stage(),LIGHT_PROFILE_COUNT,cal.profile,
         guard_runtime_profile_name(cal.profile),
         (unsigned long)(center1/10u),(unsigned long)(center1%10u),
         (unsigned long)tolerance1,
         (unsigned long)(center2/10u),(unsigned long)(center2%10u),
         (unsigned long)tolerance2,(unsigned long)result->samples,
         (unsigned long)calibration_store_revision(),
         (unsigned)constrained1,(unsigned)constrained2);
    return true;
}

static void persist_pending_photocells(uint32_t now) {
    if(ABVM_ALPHA_MODE) {
        photocell_pending_mask=0u;
        photocell_persist_attempted=false;
        return;
    }
    if(!photocell_pending_mask||guard_runtime_running()||
       (photocell_persist_attempted&&
        (uint32_t)(now-photocell_last_persist_at)<DRIFT_PERSIST_RETRY_MS))
        return;
    uint16_t centers1[LIGHT_PROFILE_COUNT]={0};
    uint16_t tolerances1[LIGHT_PROFILE_COUNT]={0};
    uint16_t centers2[LIGHT_PROFILE_COUNT]={0};
    uint16_t tolerances2[LIGHT_PROFILE_COUNT]={0};
    for(uint8_t i=0u;i<LIGHT_PROFILE_COUNT;++i) {
        if(!(photocell_pending_mask&(uint16_t)(1u<<i)))continue;
        bool calibrated1=false,calibrated2=false;
        if(!guard_runtime_get_profile_photocell_calibration(
                (uint8_t)(i+1u),&centers1[i],&tolerances1[i],&calibrated1)||
           !guard_runtime_get_profile_photocell2_calibration(
                (uint8_t)(i+1u),&centers2[i],&tolerances2[i],&calibrated2)||
           !calibrated1||!calibrated2)
            return;
    }
    photocell_persist_attempted=true;
    photocell_last_persist_at=now;
    if(calibration_store_photocell_pair_sync(photocell_pending_mask,
            centers1,tolerances1,centers2,tolerances2)) {
        photocell_pending_mask=0u;
        photocell_persist_attempted=false;
    }
}

static void emit(const char *format,...){va_list a;va_start(a,format);vsnprintf(cal.event,sizeof(cal.event),format,a);va_end(a);cal.event_pending=true;}
static void apply_saved_light(void){
    if(guard_runtime_dual_sensor_enabled()){
        if(ABVM_ALPHA_MODE) {
            uint32_t centers1[LIGHT_PROFILE_COUNT]={0};
            uint32_t tolerances1[LIGHT_PROFILE_COUNT]={0};
            uint32_t centers2[LIGHT_PROFILE_COUNT]={0};
            uint32_t tolerances2[LIGHT_PROFILE_COUNT]={0};
            uint16_t mask1=0u,mask2=0u;
            for(uint8_t id=1u;id<=LIGHT_PROFILE_COUNT;++id) {
                uint8_t i=(uint8_t)(id-1u);
                if(calibration_store_independent_get(
                        id,false,&centers1[i],&tolerances1[i]))
                    mask1|=(uint16_t)(1u<<i);
                if(calibration_store_independent_get(
                        id,true,&centers2[i],&tolerances2[i]))
                    mask2|=(uint16_t)(1u<<i);
            }
            if(mask1|mask2)
                (void)guard_runtime_set_independent_calibrations_mask(
                    mask1,centers1,tolerances1,mask2,centers2,tolerances2);
            /* Never fall back to the legacy paired ellipse in Alpha. */
            return;
        }
        uint32_t means[LIGHT_PROFILE_COUNT],mean_tolerances[LIGHT_PROFILE_COUNT];
        int32_t differences[LIGHT_PROFILE_COUNT];
        uint32_t difference_tolerances[LIGHT_PROFILE_COUNT];
        uint16_t photocell_centers[LIGHT_PROFILE_COUNT]={0};
        uint16_t photocell_tolerances[LIGHT_PROFILE_COUNT]={0};
        uint16_t photocell2_centers[LIGHT_PROFILE_COUNT]={0};
        uint16_t photocell2_tolerances[LIGHT_PROFILE_COUNT]={0};
        uint16_t saved_mask=0u;
        uint16_t saved_photocell_center_mask=0u;
        uint16_t saved_photocell_tolerance_mask=0u;
        uint16_t saved_photocell2_mask=0u;
        for(uint8_t i=0;i<LIGHT_PROFILE_COUNT;++i){
            uint8_t id=(uint8_t)(i+1u);
            if(!guard_runtime_get_profile_pair_calibration(id,&means[i],
                    &mean_tolerances[i],&differences[i],
                    &difference_tolerances[i]))return;
            uint32_t saved_mean;int32_t saved_difference;
            if(calibration_store_dual_light_get(id,&saved_mean,&saved_difference)){
                means[i]=saved_mean;
                differences[i]=saved_difference;
                saved_mask|=(uint16_t)(1u<<i);
            }
            uint32_t saved_mean_tolerance,saved_difference_tolerance;
            if(calibration_store_dual_light_tolerance_get(id,
                    &saved_mean_tolerance,&saved_difference_tolerance)){
                mean_tolerances[i]=saved_mean_tolerance;
                difference_tolerances[i]=saved_difference_tolerance;
            }
            bool photocell_calibrated=false;
            if(guard_runtime_get_profile_photocell_calibration(id,
                    &photocell_centers[i],&photocell_tolerances[i],
                    &photocell_calibrated)){
                uint16_t saved_center,saved_tolerance;
                if(calibration_store_photocell_center_get(id,&saved_center)){
                    photocell_centers[i]=saved_center;
                    saved_photocell_center_mask|=(uint16_t)(1u<<i);
                }
                if(calibration_store_photocell_tolerance_get(id,
                        &saved_tolerance)){
                    photocell_tolerances[i]=saved_tolerance;
                    saved_photocell_tolerance_mask|=(uint16_t)(1u<<i);
                }
                if(calibration_store_photocell2_center_get(id,&saved_center)&&
                   calibration_store_photocell2_tolerance_get(id,
                        &saved_tolerance)){
                    photocell2_centers[i]=saved_center;
                    photocell2_tolerances[i]=saved_tolerance;
                    saved_photocell2_mask|=(uint16_t)(1u<<i);
                }
            }
        }
        /* Restore saved centers and any mutable tolerances as one transaction,
         * checking them against the profiles in this UF2 and the saved rows. */
        if(saved_mask)
            (void)guard_runtime_set_profile_pair_calibrations_mask(saved_mask,
                means,mean_tolerances,differences,difference_tolerances);
        if(saved_photocell_tolerance_mask)
            (void)guard_runtime_set_profile_photocell_tolerances_mask(
                saved_photocell_tolerance_mask,photocell_tolerances);
        if(saved_photocell_center_mask)
            (void)guard_runtime_set_profile_photocell_centers_mask(
                saved_photocell_center_mask,photocell_centers);
        if(saved_photocell2_mask)
            (void)guard_runtime_set_profile_photocell2_calibrations_mask(
                saved_photocell2_mask,photocell2_centers,
                photocell2_tolerances);
        return;
    }
    uint32_t base_low[LIGHT_PROFILE_COUNT],base_high[LIGHT_PROFILE_COUNT];
    uint32_t centers[LIGHT_PROFILE_COUNT];
    uint32_t fitted_low[LIGHT_PROFILE_COUNT],fitted_high[LIGHT_PROFILE_COUNT];
    bool any_saved=false;
    for(uint8_t i=0;i<LIGHT_PROFILE_COUNT;++i){
        uint8_t id=(uint8_t)(i+1u);
        if(!guard_runtime_get_profile_range(id,&base_low[i],&base_high[i]))return;
        if(calibration_store_light_get(id,&base_low[i],&base_high[i]))any_saved=true;
        if(!calibration_store_light_center(id,&centers[i]))
            centers[i]=base_low[i]+(base_high[i]-base_low[i])/2u;
    }
    if(!any_saved)return;
    memcpy(fitted_low,base_low,sizeof(fitted_low));
    memcpy(fitted_high,base_high,sizeof(fitted_high));
    if(!light_ranges_fit(fitted_low,fitted_high,centers,NULL))return;
    for(uint8_t i=0;i<LIGHT_PROFILE_COUNT;++i)
        (void)guard_runtime_set_profile_range((uint8_t)(i+1u),fitted_low[i],fitted_high[i]);
}
void calibration_runtime_init(const AbvmVm *vm){
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
    alpha_recovery_store_pending=false;
    alpha_recovery_store_profile=0u;
    alpha_recovery_store_secondary=false;
    alpha_recovery_store_center=0u;
#endif
#if defined(ABVM_ALPHA_ANCHOR_POLICY_LAB) && ABVM_ALPHA_ANCHOR_POLICY_LAB
    memset(lab_original,0,sizeof(lab_original));memset(lab_mask,0,sizeof(lab_mask));
#endif
runtime_vm=vm;memset(&cal,0,sizeof(cal));reset_drift_capture();reset_adaptive_capture(&photocell_learning);reset_adaptive_capture(&primary_learning);reset_adaptive_capture(&secondary_learning);drift_pending_mask=0u;drift_persist_attempted=false;photocell_pending_mask=0u;photocell_persist_attempted=false;alpha_primary_recovery_latch=0u;alpha_secondary_recovery_latch=0u;alpha_pending_primary_mask=0u;alpha_pending_secondary_mask=0u;alpha_persist_attempted=false;alpha_last_persist_at=0u;alpha_last_pair_valid=false;alpha_last_primary_at=0u;alpha_last_secondary_at=0u;alpha_recovery_reset(&alpha_primary_recovery);alpha_recovery_reset(&alpha_secondary_recovery);calibration_store_init(vm);apply_saved_light();}
bool calibration_runtime_active(void){return cal.mode!=CAL_MODE_NONE;}
CalibrationMode calibration_runtime_mode(void){return cal.mode;}
static uint8_t light_stage(void){return (uint8_t)(cal.light_slot+1u);}
static void enter_light(void){memset(&cal,0,sizeof(cal));cal.mode=CAL_MODE_LIGHT;cal.phase=PHASE_READY;cal.dual_sensor=guard_runtime_dual_sensor_enabled();cal.light_slot=0u;cal.profile=LIGHT_CALIBRATION_ORDER[0];emit("EVT|CAL|mode=ready|kind=light|dual=%u|stage=1|count=%u|profile=%u|id=%s|seconds=5",cal.dual_sensor?1u:0u,LIGHT_PROFILE_COUNT,cal.profile,guard_runtime_profile_name(cal.profile));}
static void enter_sound(void){memset(&cal,0,sizeof(cal));cal.mode=CAL_MODE_SOUND;cal.phase=PHASE_READY;cal.profile=1u;emit("EVT|SOUNDCAL|mode=ready|id=1|silence=3|sound=30");}
static void exit_mode(void){CalibrationMode old=cal.mode;if(old==CAL_MODE_LIGHT)photocell_sensor_capture_cancel();cal.mode=CAL_MODE_NONE;cal.phase=PHASE_READY;emit("EVT|%s|mode=exited|revision=%lu",old==CAL_MODE_LIGHT?"CAL":"SOUNDCAL",(unsigned long)calibration_store_revision());}
bool calibration_runtime_blue_long(uint32_t now){
    (void)now;
    if(cal.mode==CAL_MODE_NONE){
        enter_light();return true;
    }
    if(cal.mode==CAL_MODE_LIGHT){exit_mode();return true;}
    return false;
}
bool calibration_runtime_yellow_long(uint32_t now){(void)now;if(cal.mode==CAL_MODE_NONE){enter_sound();return true;}if(cal.mode==CAL_MODE_SOUND){exit_mode();return true;}return false;}
bool calibration_runtime_blue_short(uint32_t now){(void)now;if(cal.mode==CAL_MODE_LIGHT){if(cal.phase==PHASE_LIGHT_SAMPLE)return true;cal.light_slot=(uint8_t)((cal.light_slot+1u)%LIGHT_PROFILE_COUNT);cal.profile=LIGHT_CALIBRATION_ORDER[cal.light_slot];cal.phase=PHASE_READY;emit("EVT|CAL|mode=ready|kind=light|dual=%u|stage=%u|count=%u|profile=%u|id=%s|seconds=5",cal.dual_sensor?1u:0u,light_stage(),LIGHT_PROFILE_COUNT,cal.profile,guard_runtime_profile_name(cal.profile));return true;}if(cal.mode==CAL_MODE_SOUND){if(cal.phase==PHASE_SOUND_SILENCE||cal.phase==PHASE_SOUND_TARGET)return true;cal.profile=cal.profile>=SOUND_PROFILE_COUNT?1u:(uint8_t)(cal.profile+1u);cal.phase=PHASE_READY;emit("EVT|SOUNDCAL|mode=ready|id=%u|silence=3|sound=30",cal.profile);return true;}return false;}
bool calibration_runtime_yellow_short(uint32_t now){
    if(cal.mode==CAL_MODE_LIGHT){
        if(cal.phase==PHASE_READY){bool started=cal.dual_sensor?
            light_sensor_pair_calibration_start(LIGHT_SAMPLE_MS,now):
            light_sensor_calibration_start(LIGHT_SAMPLE_MS,now);
            if(!started){
                if(cal.dual_sensor)
                    emit("ERR|CAL|DUAL-PAIR-UNAVAILABLE|stage=%u|profile=%u",
                         light_stage(),cal.profile);
                else emit("ERR|CAL|START|kind=light");
                return true;
            }
            if(cal.dual_sensor&&guard_runtime_photocell_enabled())
                photocell_sensor_capture_start();
            cal.phase=PHASE_LIGHT_SAMPLE;emit("EVT|CAL|mode=started|kind=light|dual=%u|stage=%u|count=%u|profile=%u|id=%s|seconds=5",cal.dual_sensor?1u:0u,light_stage(),LIGHT_PROFILE_COUNT,cal.profile,guard_runtime_profile_name(cal.profile));return true;}
        return true;
    }
    if(cal.mode==CAL_MODE_SOUND){if(cal.phase!=PHASE_READY&&cal.phase!=PHASE_SOUND_COMPLETE)return true;cal.silence_peak=cal.sound_peak=0u;cal.phase=PHASE_SOUND_SILENCE;cal.phase_started=now;if(!arm_uart_sound_calibration_start(now,SOUND_SAMPLE_MS)){cal.phase=PHASE_READY;emit("ERR|SOUNDCAL|START|id=%u",cal.profile);}else emit("EVT|SOUNDCAL|mode=silence|id=%u|seconds=3",cal.profile);return true;}
    return false;
}
bool calibration_runtime_light_snapshot(uint32_t lows[9],uint32_t highs[9],uint32_t centers[9]){
    if(guard_runtime_dual_sensor_enabled())return false;
    for(uint8_t i=0;i<9u;i++){
        if(!guard_runtime_get_profile_range((uint8_t)(i+1u),&lows[i],&highs[i]))return false;
        if(!calibration_store_light_center((uint8_t)(i+1u),&centers[i]))
            centers[i]=lows[i]+(highs[i]-lows[i])/2u;
    }
    return true;
}
bool calibration_runtime_light_sync(uint32_t lows[9],uint32_t highs[9],uint32_t centers[9],uint16_t tolerance){
    if(guard_runtime_dual_sensor_enabled())return false;
    uint32_t base_low[9],base_high[9],current_low[9],current_high[9],current_center[9];
    uint32_t fitted_low[9],fitted_high[9],saved_low,saved_high;
    if(!calibration_runtime_light_snapshot(current_low,current_high,current_center))return false;
    for(uint8_t i=0;i<9u;i++){
        /* A read-back followed by Save/Send is a round trip, not a new nominal
         * calibration. Keep the untrimmed bounds so later fits can widen fairly. */
        bool unchanged=lows[i]==current_low[i]&&highs[i]==current_high[i]&&
                       centers[i]==current_center[i]&&
                       calibration_store_light_get((uint8_t)(i+1u),&saved_low,&saved_high);
        base_low[i]=unchanged?saved_low:lows[i];
        base_high[i]=unchanged?saved_high:highs[i];
    }
    memcpy(fitted_low,base_low,sizeof(fitted_low));
    memcpy(fitted_high,base_high,sizeof(fitted_high));
    if(!light_ranges_fit(fitted_low,fitted_high,centers,NULL))return false;
    /* Persist the requested bounds, not the fitted ones. The fitted ranges are
     * derived from all nine profiles at boot and after every calibration. */
    if(!calibration_store_light_sync(0x1ffu,base_low,base_high,centers,tolerance))return false;
    for(uint8_t i=0;i<9u;i++)
        (void)guard_runtime_set_profile_range((uint8_t)(i+1u),fitted_low[i],fitted_high[i]);
    return true;
}
static bool calibration_runtime_light_base_snapshot(uint32_t lows[9],uint32_t highs[9],
                                                     uint32_t centers[9]){
    for(uint8_t i=0;i<9u;i++){
        uint8_t id=(uint8_t)(i+1u);
        if(!calibration_store_light_get(id,&lows[i],&highs[i])&&
           !guard_runtime_get_profile_range(id,&lows[i],&highs[i]))return false;
        if(!calibration_store_light_center(id,&centers[i]))
            centers[i]=lows[i]+(highs[i]-lows[i])/2u;
        if(lows[i]>centers[i]||centers[i]>highs[i])return false;
    }
    return true;
}
static bool fit_and_save_light(uint32_t center,uint32_t low,uint32_t high,
                               uint32_t tolerance,uint32_t samples){
    uint32_t base_low[9],base_high[9],centers[9];
    uint32_t fitted_low[9],fitted_high[9];uint16_t changed=0;
    uint8_t selected=(uint8_t)(cal.profile-1u);
    if(!calibration_runtime_light_base_snapshot(base_low,base_high,centers)){
        emit("ERR|CAL|FIT|id=%s|reason=profile-missing",guard_runtime_profile_name(cal.profile));return false;
    }
    base_low[selected]=low;base_high[selected]=high;centers[selected]=center;
    memcpy(fitted_low,base_low,sizeof(fitted_low));
    memcpy(fitted_high,base_high,sizeof(fitted_high));
    if(!light_ranges_fit(fitted_low,fitted_high,centers,&changed)){
        emit("ERR|CAL|FIT|id=%s|reason=centers-too-close",guard_runtime_profile_name(cal.profile));return false;
    }
    /* Store all requested intervals and centres atomically. Only the fitted
     * runtime copy is trimmed, so subsequent calibrations can refit fairly. */
    if(!calibration_store_light_sync(0x1ffu,base_low,base_high,centers,(uint16_t)tolerance)){
        emit("ERR|CAL|SAVE|kind=light|id=%s",guard_runtime_profile_name(cal.profile));return false;
    }
    uint8_t adjusted=0;char changed_ids[32];size_t used=0u;
    for(uint8_t i=0;i<9u;i++){
        if(changed&(uint16_t)(1u<<i)){
            int n=snprintf(changed_ids+used,sizeof(changed_ids)-used,"%s%u",used?",":"",(unsigned)(i+1u));
            if(n>0&&(size_t)n<sizeof(changed_ids)-used)used+=(size_t)n;
            if(i!=selected)++adjusted;
        }
        (void)guard_runtime_set_profile_range((uint8_t)(i+1u),fitted_low[i],fitted_high[i]);
    }
    if(!used)snprintf(changed_ids,sizeof(changed_ids),"none");
    cal.phase=PHASE_READY;
    emit("EVT|CAL|mode=saved|kind=light|stage=%u|count=%u|profile=%u|id=%s|center=%lu|low=%lu|high=%lu|samples=%lu|fit=%u|adjusted=%u|changed=%s|revision=%lu",
         light_stage(),LIGHT_PROFILE_COUNT,cal.profile,guard_runtime_profile_name(cal.profile),
         (unsigned long)center,(unsigned long)fitted_low[selected],(unsigned long)fitted_high[selected],
         (unsigned long)samples,changed?1u:0u,adjusted,changed_ids,(unsigned long)calibration_store_revision());
    return true;
}
static bool save_dual_light(const LightCalibrationResult *result){
    if(ABVM_ALPHA_MODE)return save_alpha_independent_light(result);
    uint8_t selected=(uint8_t)(cal.profile-1u);
    uint32_t means[LIGHT_PROFILE_COUNT];
    uint32_t mean_tolerances[LIGHT_PROFILE_COUNT];
    int32_t differences[LIGHT_PROFILE_COUNT];
    uint32_t difference_tolerances[LIGHT_PROFILE_COUNT];
    for(uint8_t i=0u;i<LIGHT_PROFILE_COUNT;++i)
        if(!guard_runtime_get_profile_pair_calibration((uint8_t)(i+1u),
                &means[i],&mean_tolerances[i],&differences[i],
                &difference_tolerances[i])){
            emit("ERR|CAL|DUAL-PROFILE|id=%s",
                 guard_runtime_profile_name(cal.profile));
            return false;
        }
    means[selected]=result->mean_center_half_tenths;
    differences[selected]=result->difference_center_tenths;
    uint16_t update_mask=(uint16_t)(1u<<selected);
    uint16_t calibrated_mask=(uint16_t)(
        guard_runtime_dual_calibration_mask()|update_mask);
    if(!guard_runtime_validate_profile_pair_calibration_values_mask(
            calibrated_mask,means,mean_tolerances,differences,
            difference_tolerances)){
        emit("ERR|CAL|DUAL-FIT|id=%s|reason=out-of-range",
             guard_runtime_profile_name(cal.profile));
        return false;
    }
    if(!calibration_store_dual_light_sync((uint16_t)(1u<<selected),means,
            mean_tolerances,differences,difference_tolerances)){
        emit("ERR|CAL|SAVE|kind=light|id=%s",guard_runtime_profile_name(cal.profile));
        return false;
    }
    /* Keep the measured center even when the BH1750 pair overlaps another
     * profile. Runtime adjudication will use the LDRs only among BH matches. */
    if(!guard_runtime_set_profile_pair_calibrations_mask(update_mask,means,
            mean_tolerances,differences,difference_tolerances)){
        emit("ERR|CAL|DUAL-STATE|id=%s",guard_runtime_profile_name(cal.profile));
        return false;
    }
    uint16_t photocell_center=0u,photocell_tolerance=0u;
    uint16_t photocell2_center=0u,photocell2_tolerance=0u;
    bool photocell_calibrated=false,photocell2_calibrated=false;
    if(guard_runtime_photocell_enabled()&&
       photocell_sensor_capture_finish_pair(&photocell_center,
                                             &photocell2_center)) {
        uint16_t previous_center=0u;
        bool already_calibrated=false;
        if(!guard_runtime_get_profile_photocell_calibration(cal.profile,
                &previous_center,&photocell_tolerance,&already_calibrated)) {
            emit("ERR|CAL|PHOTO-STATE|id=%s",
                 guard_runtime_profile_name(cal.profile));
            return false;
        }
        /* Preserve independent per-LDR tolerances. The second LDR starts with
         * the first LDR's profile tolerance, then retains its own saved value. */
        photocell2_tolerance=photocell_tolerance;
        (void)calibration_store_photocell2_tolerance_get(
            cal.profile,&photocell2_tolerance);
        uint16_t centers[LIGHT_PROFILE_COUNT]={0};
        uint16_t tolerances[LIGHT_PROFILE_COUNT]={0};
        uint16_t centers2[LIGHT_PROFILE_COUNT]={0};
        uint16_t tolerances2[LIGHT_PROFILE_COUNT]={0};
        centers[selected]=photocell_center;
        tolerances[selected]=photocell_tolerance;
        centers2[selected]=photocell2_center;
        tolerances2[selected]=photocell2_tolerance;
        if(!calibration_store_photocell_pair_sync(
                (uint16_t)(1u<<selected),centers,tolerances,centers2,
                tolerances2)||
           !guard_runtime_set_profile_photocell_pair_calibrations_mask(
                (uint16_t)(1u<<selected),centers,tolerances,centers2,
                tolerances2)) {
            emit("ERR|CAL|PHOTO-SAVE|id=%s",
                 guard_runtime_profile_name(cal.profile));
            return false;
        }
        photocell_calibrated=true;
        photocell2_calibrated=true;
        (void)previous_center;
        (void)already_calibrated;
    } else if(guard_runtime_photocell_enabled()) {
        photocell_sensor_capture_cancel();
    }
    cal.phase=PHASE_READY;
    emit("EVT|CAL|mode=saved|kind=light|dual=1|stage=%u|count=%u|profile=%u|id=%s|lux1=%lu.%lu|lux2=%lu.%lu|mean=%lu.%lu|contrast-tenths=%ld|mean-tolerance-half-tenths=%lu|contrast-tolerance-tenths=%lu|photocell-calibrated=%u|photocell-adc=%u|photocell-tolerance=%u|photocell2-calibrated=%u|photocell2-adc=%u|photocell2-tolerance=%u|samples=%lu|revision=%lu",
         light_stage(),LIGHT_PROFILE_COUNT,cal.profile,
         guard_runtime_profile_name(cal.profile),
         (unsigned long)(result->average_primary_tenths/10u),
         (unsigned long)(result->average_primary_tenths%10u),
         (unsigned long)(result->average_secondary_tenths/10u),
         (unsigned long)(result->average_secondary_tenths%10u),
         (unsigned long)(((result->mean_center_half_tenths+1u)/2u)/10u),
         (unsigned long)(((result->mean_center_half_tenths+1u)/2u)%10u),
         (long)result->difference_center_tenths,
         (unsigned long)mean_tolerances[selected],
         (unsigned long)difference_tolerances[selected],
         photocell_calibrated?1u:0u,
         (unsigned)photocell_center,(unsigned)photocell_tolerance,
         photocell2_calibrated?1u:0u,
         (unsigned)photocell2_center,(unsigned)photocell2_tolerance,
         (unsigned long)result->samples,
         (unsigned long)calibration_store_revision());
    return true;
}
static void service_light(void){
    LightCalibrationResult r;
    if(cal.mode!=CAL_MODE_LIGHT||cal.phase!=PHASE_LIGHT_SAMPLE||
       !light_sensor_calibration_take(&r))return;
    if(!r.valid||r.samples<5u||r.dual_sensor!=cal.dual_sensor){
        cal.phase=PHASE_READY;
        emit("ERR|CAL|UNSTABLE|kind=light|dual=%u|stage=%u|count=%u|profile=%u",
             cal.dual_sensor?1u:0u,
             light_stage(),LIGHT_PROFILE_COUNT,cal.profile);return;
    }
    if(cal.dual_sensor){
        if(!save_dual_light(&r))cal.phase=PHASE_READY;
        return;
    }
    uint32_t center=r.average_tenths;
    uint32_t tolerance=calibration_store_light_tolerance();
    uint32_t low=center>tolerance?center-tolerance:0u;
    uint32_t high=center+tolerance;
    if(high>1000000u){cal.phase=PHASE_READY;emit("ERR|CAL|FIT|reason=out-of-range");return;}
    if(!fit_and_save_light(center,low,high,tolerance,r.samples))cal.phase=PHASE_READY;
}
static void request_sound(uint32_t now){if(!arm_uart_sound_calibration_start(now,SOUND_SAMPLE_MS))emit("ERR|SOUNDCAL|ARM-BUSY|id=%u",cal.profile);}
static void service_sound(uint32_t now){uint16_t avg,peak;if(cal.mode!=CAL_MODE_SOUND||!arm_uart_sound_calibration_take(&avg,&peak))return;if(cal.phase==PHASE_SOUND_SILENCE){if(avg>cal.silence_peak)cal.silence_peak=avg;if(peak>cal.silence_peak)cal.silence_peak=peak;if((int32_t)(now-(cal.phase_started+SOUND_SILENCE_MS))>=0){cal.phase=PHASE_SOUND_TARGET;cal.phase_started=now;emit("EVT|SOUNDCAL|mode=sound|id=%u|seconds=30|silence=%u",cal.profile,cal.silence_peak);}request_sound(now);return;}if(cal.phase==PHASE_SOUND_TARGET){if(avg>cal.sound_peak)cal.sound_peak=avg;if(peak>cal.sound_peak)cal.sound_peak=peak;if((int32_t)(now-(cal.phase_started+SOUND_TARGET_MS))<0){request_sound(now);return;}if(cal.sound_peak<=cal.silence_peak+SOUND_MIN_SEPARATION){cal.phase=PHASE_READY;emit("ERR|SOUNDCAL|NO-SEPARATION|id=%u|silence=%u|peak=%u",cal.profile,cal.silence_peak,cal.sound_peak);return;}uint16_t threshold=(uint16_t)((cal.silence_peak+cal.sound_peak)/2u);if(!calibration_store_sound_set(cal.profile,threshold,SOUND_MINIMUM_MS,cal.silence_peak,cal.sound_peak)){cal.phase=PHASE_READY;emit("ERR|SOUNDCAL|SAVE|id=%u",cal.profile);return;}cal.phase=PHASE_SOUND_COMPLETE;emit("EVT|SOUNDCAL|mode=saved|id=%u|threshold=%u|min=%u|silence=%u|peak=%u|revision=%lu",cal.profile,threshold,SOUND_MINIMUM_MS,cal.silence_peak,cal.sound_peak,(unsigned long)calibration_store_revision());}}
void calibration_runtime_service(uint32_t now){service_light();service_sound(now);collect_supervised_learning(now);collect_dual_drift(now);persist_pending_drift(now);persist_pending_alpha_centers(now);persist_pending_photocells(now);}
bool calibration_runtime_take_event(char *out,uint32_t size){if(!cal.event_pending||!out||!size)return false;snprintf(out,size,"%s",cal.event);cal.event_pending=false;return true;}
