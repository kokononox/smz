#include "calibration_runtime.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "arm_uart_mouse.h"
#include "calibration_store.h"
#include "guard_runtime.h"
#include "light_sensor.h"
#include "light_range_fit.h"
#include "photocell_sensor.h"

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
#define SELF_RECOVERY_CAPTURE_MS 5000u
#define SELF_RECOVERY_SAMPLE_MS 150u
#define SELF_RECOVERY_MIN_SAMPLES 20u
#define PHOTO_INITIAL_TOLERANCE 150u
#define PHOTO_INITIAL_MAX_MAD 12u
#define PHOTO_INITIAL_MAX_P80 30u
#define PHOTO_LEARN_MAX_STEP 8
#define AXIS_LEARN_MAX_STEP 10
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
enum {
    SELF_RECOVERY_PRIMARY = 1u << 0,
    SELF_RECOVERY_SECONDARY = 1u << 1,
    SELF_RECOVERY_PHOTOCELL1 = 1u << 2,
    SELF_RECOVERY_PHOTOCELL2 = 1u << 3,
    SELF_RECOVERY_PHOTOCELL3 = 1u << 4
};
typedef struct TripleRecoveryCapture {
    bool active;
    uint8_t profile;
    uint8_t targets;
    uint8_t count;
    uint32_t started_at;
    uint32_t last_sample_at;
    uint32_t last_at[5];
    uint32_t lux1[DRIFT_MAX_SAMPLES];
    uint32_t lux2[DRIFT_MAX_SAMPLES];
    uint16_t photocells[3][DRIFT_MAX_SAMPLES];
} TripleRecoveryCapture;
static AdaptiveCapture photocell_learning;
static AdaptiveCapture primary_learning;
static AdaptiveCapture secondary_learning;
static TripleRecoveryCapture triple_recovery;
static uint16_t photocell_pending_mask;
static bool photocell_persist_attempted;
static uint32_t photocell_last_persist_at;
static uint16_t triple_recovery_pending_mask;
static bool triple_recovery_persist_attempted;
static uint32_t triple_recovery_last_persist_at;
static void emit(const char *format,...);

static void reset_drift_capture(void) {
    memset(&drift, 0, sizeof(drift));
}
static void reset_adaptive_capture(AdaptiveCapture *capture) {
    memset(capture, 0, sizeof(*capture));
}
static void reset_triple_recovery(void) {
    memset(&triple_recovery,0,sizeof(triple_recovery));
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

static bool get_profile_photocell(uint8_t profile,uint8_t channel,
    uint16_t *center,uint16_t *tolerance,bool *calibrated) {
    if(channel==0u)
        return guard_runtime_get_profile_photocell_calibration(
            profile,center,tolerance,calibrated);
    if(channel==1u)
        return guard_runtime_get_profile_photocell2_calibration(
            profile,center,tolerance,calibrated);
    if(channel==2u)
        return guard_runtime_get_profile_photocell3_calibration(
            profile,center,tolerance,calibrated);
    return false;
}

static bool triple_recovery_inputs(uint32_t now,uint8_t *profile_out,
    uint8_t *targets_out,LightSensorSnapshot *light,uint16_t photo[3],
    uint32_t ages[5]) {
    uint32_t millivolts=0u;
    if(!profile_out||!targets_out||!light||!photo||!ages||
       !guard_runtime_triple_photocell_enabled()||
       !guard_runtime_running()||guard_runtime_paused()||
       cal.mode!=CAL_MODE_NONE||light_sensor_calibration_active())
        return false;
    uint8_t profile=guard_runtime_active_profile();
    if(profile<1u||profile>LIGHT_PROFILE_COUNT||
       !light_sensor_latest_pair(light,now)||!light->primary_valid||
       !light->secondary_present||!light->secondary_valid||
       light->primary_age_ms>1000u||light->secondary_age_ms>1000u||
       !photocell_sensor_latest(&photo[0],&millivolts,&ages[2],now)||
       !photocell_sensor_latest_second(&photo[1],&millivolts,&ages[3],now)||
       !photocell_sensor_latest_third(&photo[2],&millivolts,&ages[4],now))
        return false;
    ages[0]=light->primary_age_ms;
    ages[1]=light->secondary_age_ms;
    for(uint8_t i=0u;i<5u;++i)
        if(ages[i]>1000u)return false;
    uint32_t min_age=ages[0],max_age=ages[0];
    for(uint8_t i=1u;i<5u;++i) {
        if(ages[i]<min_age)min_age=ages[i];
        if(ages[i]>max_age)max_age=ages[i];
    }
    if(max_age-min_age>250u||photo[0]>4095u||photo[1]>4095u||
       photo[2]>4095u||light->primary_lux_tenths>10000000u||
       light->secondary_lux_tenths>10000000u)
        return false;

    uint8_t primary=guard_runtime_unique_primary_profile(
        light->primary_lux_tenths);
    uint8_t secondary=guard_runtime_unique_secondary_profile(
        light->secondary_lux_tenths);
    bool photo_match[3]={false,false,false};
    uint8_t photo_votes=0u;
    for(uint8_t channel=0u;channel<3u;++channel) {
        uint16_t center=0u,tolerance=0u;
        bool calibrated=false;
        if(!get_profile_photocell(profile,channel,&center,&tolerance,
                                  &calibrated))
            return false;
        photo_match[channel]=calibrated&&
            guard_runtime_profile_matches_photocell_channel(
                profile,channel,photo[channel]);
        if(photo_match[channel])++photo_votes;
    }
    bool both_axes_confirm=primary==profile&&secondary==profile;
    bool pair_confirms=guard_runtime_profile_matches_pair(profile,
        light->primary_lux_tenths,light->secondary_lux_tenths);
    bool photo_majority=photo_votes>=2u;
    if(!both_axes_confirm&&
       !(photo_majority&&(pair_confirms||primary==profile||
                          secondary==profile)))
        return false;

    uint8_t targets=0u;
    if(!both_axes_confirm&&photo_majority) {
        if(primary!=profile)targets|=SELF_RECOVERY_PRIMARY;
        if(secondary!=profile)targets|=SELF_RECOVERY_SECONDARY;
    }
    if(both_axes_confirm||photo_majority) {
        if(!photo_match[0])targets|=SELF_RECOVERY_PHOTOCELL1;
        if(!photo_match[1])targets|=SELF_RECOVERY_PHOTOCELL2;
        if(!photo_match[2])targets|=SELF_RECOVERY_PHOTOCELL3;
    }
    if(!targets)return false;
    *profile_out=profile;
    *targets_out=targets;
    return true;
}

static bool apply_triple_recovery(const TripleRecoveryCapture *capture) {
    if(!capture||capture->count<SELF_RECOVERY_MIN_SAMPLES||
       !guard_runtime_running()||guard_runtime_paused()||
       guard_runtime_active_profile()!=capture->profile)
        return false;
    const uint8_t index=(uint8_t)(capture->profile-1u);
    const uint16_t bit=(uint16_t)(1u<<index);
    uint32_t means[LIGHT_PROFILE_COUNT]={0};
    uint32_t mean_tolerances[LIGHT_PROFILE_COUNT]={0};
    int32_t differences[LIGHT_PROFILE_COUNT]={0};
    uint32_t difference_tolerances[LIGHT_PROFILE_COUNT]={0};
    for(uint8_t i=0u;i<LIGHT_PROFILE_COUNT;++i)
        if(!guard_runtime_get_profile_pair_calibration((uint8_t)(i+1u),
                &means[i],&mean_tolerances[i],&differences[i],
                &difference_tolerances[i]))
            return false;

    uint32_t current_mean=means[index];
    int32_t current_difference=differences[index];
    int64_t current1_twice=(int64_t)current_mean-current_difference;
    int64_t current2_twice=(int64_t)current_mean+current_difference;
    if(current1_twice<0||current2_twice<0)return false;
    int64_t next1=(current1_twice+1)/2;
    int64_t next2=(current2_twice+1)/2;
    uint64_t radius64=((uint64_t)mean_tolerances[index]+
                       difference_tolerances[index]+1u)/2u+1u;
    if(radius64>UINT32_MAX)return false;
    uint32_t radius=(uint32_t)radius64;
    if(capture->targets&SELF_RECOVERY_PRIMARY) {
        uint32_t samples[DRIFT_MAX_SAMPLES];
        memcpy(samples,capture->lux1,
               (size_t)capture->count*sizeof(samples[0]));
        uint32_t center=median_u32(samples,capture->count);
        if(!stable_light_axis(capture->lux1,capture->count,radius)||
           center>10000000u)return false;
        next1=center;
    }
    if(capture->targets&SELF_RECOVERY_SECONDARY) {
        uint32_t samples[DRIFT_MAX_SAMPLES];
        memcpy(samples,capture->lux2,
               (size_t)capture->count*sizeof(samples[0]));
        uint32_t center=median_u32(samples,capture->count);
        if(!stable_light_axis(capture->lux2,capture->count,radius)||
           center>10000000u)return false;
        next2=center;
    }
    if(next1<0||next1>10000000||next2<0||next2>10000000)
        return false;
    if(capture->targets&(SELF_RECOVERY_PRIMARY|
                         SELF_RECOVERY_SECONDARY)) {
        int64_t next_mean=next1+next2;
        int64_t next_difference=next2-next1;
        if(next_mean<0||next_mean>20000000||
           next_difference<-10000000||next_difference>10000000)
            return false;
        means[index]=(uint32_t)next_mean;
        differences[index]=(int32_t)next_difference;
        uint16_t pair_mask=(uint16_t)(
            guard_runtime_dual_calibration_mask()|bit);
        if(!guard_runtime_validate_profile_pair_calibrations_mask(
                pair_mask,means,mean_tolerances,differences,
                difference_tolerances))
            return false;
    }

    uint16_t centers1[LIGHT_PROFILE_COUNT]={0u};
    uint16_t tolerances1[LIGHT_PROFILE_COUNT]={0u};
    uint16_t centers2[LIGHT_PROFILE_COUNT]={0u};
    uint16_t tolerances2[LIGHT_PROFILE_COUNT]={0u};
    uint16_t centers3[LIGHT_PROFILE_COUNT]={0u};
    uint16_t tolerances3[LIGHT_PROFILE_COUNT]={0u};
    uint16_t calibrated1_mask=0u,calibrated2_mask=0u,
             calibrated3_mask=0u;
    for(uint8_t channel=0u;channel<3u;++channel) {
        bool calibrated=false;
        uint16_t *center_slot=channel==0u?&centers1[index]:
            channel==1u?&centers2[index]:&centers3[index];
        uint16_t *tolerance_slot=channel==0u?&tolerances1[index]:
            channel==1u?&tolerances2[index]:&tolerances3[index];
        uint16_t *calibrated_mask=channel==0u?&calibrated1_mask:
            channel==1u?&calibrated2_mask:&calibrated3_mask;
        if(!get_profile_photocell(capture->profile,channel,
                center_slot,tolerance_slot,&calibrated)||
           !*tolerance_slot||*tolerance_slot>4095u)
            return false;
        if(calibrated)*calibrated_mask=bit;
        uint8_t target_bit=(uint8_t)(SELF_RECOVERY_PHOTOCELL1<<channel);
        if(!(capture->targets&target_bit))continue;
        uint16_t observed_center=median_u16_samples(
            capture->photocells[channel],capture->count);
        if(!stable_photocell_samples(capture->photocells[channel],
                capture->count,observed_center,*tolerance_slot,calibrated))
            return false;
        *center_slot=observed_center;
        if(!calibrated)*tolerance_slot=PHOTO_INITIAL_TOLERANCE;
        *calibrated_mask=bit;
    }

    if(capture->targets&(SELF_RECOVERY_PRIMARY|
                         SELF_RECOVERY_SECONDARY)) {
        if(!guard_runtime_set_profile_pair_calibrations_mask(bit,means,
                mean_tolerances,differences,difference_tolerances))
            return false;
    }
    if(!guard_runtime_set_profile_photocell_triple_calibrations_mask(bit,
            centers1,tolerances1,calibrated1_mask,
            centers2,tolerances2,calibrated2_mask,
            centers3,tolerances3,calibrated3_mask))
        return false;
    triple_recovery_pending_mask|=bit;
    emit("EVT|CAL|recovery=complete|profile=%u|inputs=0x%02x|samples=%u|persist=guard-stop",
         capture->profile,capture->targets,capture->count);
    return true;
}

static void collect_triple_self_recovery(uint32_t now) {
    /* The old five-second learner changes RAM automatically and queues a
     * Flash write on Guard stop. It cannot distinguish unknown scenes from
     * drift and has no operator approval. Keep it disabled for the triple
     * descriptor until the replacement approval/verification path is wired. */
    if(guard_runtime_triple_photocell_enabled()) {
        reset_triple_recovery();
        return;
    }
    uint8_t profile=0u,targets=0u;
    LightSensorSnapshot light;
    uint16_t photo[3]={0u,0u,0u};
    uint32_t ages[5]={0u,0u,0u,0u,0u};
    if(!triple_recovery_inputs(now,&profile,&targets,&light,photo,ages)) {
        reset_triple_recovery();
        return;
    }
    if(!triple_recovery.active||triple_recovery.profile!=profile||
       triple_recovery.targets!=targets) {
        reset_triple_recovery();
        triple_recovery.active=true;
        triple_recovery.profile=profile;
        triple_recovery.targets=targets;
        triple_recovery.started_at=now;
        triple_recovery.last_sample_at=now;
        return;
    }
    if(triple_recovery.count<DRIFT_MAX_SAMPLES&&
       (uint32_t)(now-triple_recovery.last_sample_at)>=
           SELF_RECOVERY_SAMPLE_MS) {
        uint32_t timestamps[5];
        for(uint8_t i=0u;i<5u;++i)timestamps[i]=now-ages[i];
        bool fresh=true;
        if(triple_recovery.count)
            for(uint8_t i=0u;i<5u;++i)
                if(timestamps[i]==triple_recovery.last_at[i])fresh=false;
        if(fresh) {
            uint8_t at=triple_recovery.count++;
            triple_recovery.lux1[at]=light.primary_lux_tenths;
            triple_recovery.lux2[at]=light.secondary_lux_tenths;
            for(uint8_t i=0u;i<3u;++i)
                triple_recovery.photocells[i][at]=photo[i];
            memcpy(triple_recovery.last_at,timestamps,
                   sizeof(triple_recovery.last_at));
            triple_recovery.last_sample_at=now;
        }
    }
    if((uint32_t)(now-triple_recovery.started_at)>=
       SELF_RECOVERY_CAPTURE_MS) {
        if(!apply_triple_recovery(&triple_recovery))
            emit("ERR|CAL|recovery|reason=unstable-or-invalid|profile=%u|inputs=0x%02x|samples=%u",
                 triple_recovery.profile,triple_recovery.targets,
                 triple_recovery.count);
        reset_triple_recovery();
    }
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
    /* v9 recovery uses a dedicated five-second capture and independent channel
     * masks; the legacy two-channel learner must not modify healthy channels
     * while the triple-sensor recovery path is active. */
    if(guard_runtime_triple_photocell_enabled()) {
        reset_adaptive_capture(&photocell_learning);
        reset_adaptive_capture(&primary_learning);
        reset_adaptive_capture(&secondary_learning);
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
    if(guard_runtime_triple_photocell_enabled()) {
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

static void persist_pending_photocells(uint32_t now) {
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

static void persist_pending_triple_recovery(uint32_t now) {
    if(!triple_recovery_pending_mask||guard_runtime_running()||
       (triple_recovery_persist_attempted&&
        (uint32_t)(now-triple_recovery_last_persist_at)<
            DRIFT_PERSIST_RETRY_MS))
        return;
    uint32_t means[LIGHT_PROFILE_COUNT]={0};
    uint32_t mean_tolerances[LIGHT_PROFILE_COUNT]={0};
    int32_t differences[LIGHT_PROFILE_COUNT]={0};
    uint32_t difference_tolerances[LIGHT_PROFILE_COUNT]={0};
    uint16_t centers1[LIGHT_PROFILE_COUNT]={0};
    uint16_t tolerances1[LIGHT_PROFILE_COUNT]={0};
    uint16_t centers2[LIGHT_PROFILE_COUNT]={0};
    uint16_t tolerances2[LIGHT_PROFILE_COUNT]={0};
    uint16_t centers3[LIGHT_PROFILE_COUNT]={0};
    uint16_t tolerances3[LIGHT_PROFILE_COUNT]={0};
    uint16_t calibrated1_mask=0u,calibrated2_mask=0u,
             calibrated3_mask=0u;
    for(uint8_t i=0u;i<LIGHT_PROFILE_COUNT;++i) {
        const uint16_t bit=(uint16_t)(1u<<i);
        if(!(triple_recovery_pending_mask&bit))continue;
        bool calibrated1=false,calibrated2=false,calibrated3=false;
        uint8_t profile=(uint8_t)(i+1u);
        if(!guard_runtime_get_profile_pair_calibration(profile,&means[i],
                &mean_tolerances[i],&differences[i],
                &difference_tolerances[i])||
           !get_profile_photocell(profile,0u,&centers1[i],
                &tolerances1[i],&calibrated1)||
           !get_profile_photocell(profile,1u,&centers2[i],
                &tolerances2[i],&calibrated2)||
           !get_profile_photocell(profile,2u,&centers3[i],
                &tolerances3[i],&calibrated3))
            return;
        if(calibrated1)calibrated1_mask|=bit;
        if(calibrated2)calibrated2_mask|=bit;
        if(calibrated3)calibrated3_mask|=bit;
    }
    triple_recovery_persist_attempted=true;
    triple_recovery_last_persist_at=now;
    if(calibration_store_dual_light_triple_sync(
            triple_recovery_pending_mask,means,mean_tolerances,differences,
            difference_tolerances,centers1,tolerances1,calibrated1_mask,
            centers2,tolerances2,calibrated2_mask,centers3,tolerances3,
            calibrated3_mask)) {
        triple_recovery_pending_mask=0u;
        triple_recovery_persist_attempted=false;
        emit("EVT|CAL|recovery=saved|revision=%lu",
             (unsigned long)calibration_store_revision());
    }
}

static void emit(const char *format,...){va_list a;va_start(a,format);vsnprintf(cal.event,sizeof(cal.event),format,a);va_end(a);cal.event_pending=true;}
static void apply_saved_light(void){
    if(guard_runtime_dual_sensor_enabled()){
        uint32_t means[LIGHT_PROFILE_COUNT],mean_tolerances[LIGHT_PROFILE_COUNT];
        int32_t differences[LIGHT_PROFILE_COUNT];
        uint32_t difference_tolerances[LIGHT_PROFILE_COUNT];
        uint16_t photocell_centers[LIGHT_PROFILE_COUNT]={0};
        uint16_t photocell_tolerances[LIGHT_PROFILE_COUNT]={0};
        uint16_t photocell2_centers[LIGHT_PROFILE_COUNT]={0};
        uint16_t photocell2_tolerances[LIGHT_PROFILE_COUNT]={0};
        uint16_t photocell3_centers[LIGHT_PROFILE_COUNT]={0};
        uint16_t photocell3_tolerances[LIGHT_PROFILE_COUNT]={0};
        uint16_t saved_mask=0u;
        uint16_t saved_photocell_center_mask=0u;
        uint16_t saved_photocell_tolerance_mask=0u;
        uint16_t saved_photocell2_mask=0u;
        uint16_t saved_photocell_triple_mask=0u;
        uint16_t photocell1_calibrated_mask=0u;
        uint16_t photocell2_calibrated_mask=0u;
        uint16_t photocell3_calibrated_mask=0u;
        for(uint8_t i=0;i<LIGHT_PROFILE_COUNT;++i){
            uint8_t id=(uint8_t)(i+1u);
            uint16_t bit=(uint16_t)(1u<<i);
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
                if(photocell_calibrated)photocell1_calibrated_mask|=bit;
                uint16_t saved_center,saved_tolerance;
                if(calibration_store_photocell_center_get(id,&saved_center)){
                    photocell_centers[i]=saved_center;
                    saved_photocell_center_mask|=(uint16_t)(1u<<i);
                    photocell1_calibrated_mask|=bit;
                    saved_photocell_triple_mask|=bit;
                }
                if(calibration_store_photocell_tolerance_get(id,
                        &saved_tolerance)){
                    photocell_tolerances[i]=saved_tolerance;
                    saved_photocell_tolerance_mask|=(uint16_t)(1u<<i);
                    saved_photocell_triple_mask|=bit;
                }
                if(guard_runtime_triple_photocell_enabled()){
                    bool calibrated2=false,calibrated3=false;
                    if(!guard_runtime_get_profile_photocell2_calibration(id,
                            &photocell2_centers[i],
                            &photocell2_tolerances[i],&calibrated2)||
                       !guard_runtime_get_profile_photocell3_calibration(id,
                            &photocell3_centers[i],
                            &photocell3_tolerances[i],&calibrated3))return;
                    if(calibrated2)photocell2_calibrated_mask|=bit;
                    if(calibrated3)photocell3_calibrated_mask|=bit;
                    if(calibration_store_photocell2_center_get(id,&saved_center)){
                        photocell2_centers[i]=saved_center;
                        photocell2_calibrated_mask|=bit;
                        saved_photocell2_mask|=bit;
                        saved_photocell_triple_mask|=bit;
                    }
                    if(calibration_store_photocell2_tolerance_get(id,
                            &saved_tolerance)){
                        photocell2_tolerances[i]=saved_tolerance;
                        saved_photocell_triple_mask|=bit;
                    }
                    if(calibration_store_photocell3_center_get(id,&saved_center)){
                        photocell3_centers[i]=saved_center;
                        photocell3_calibrated_mask|=bit;
                        saved_photocell_triple_mask|=bit;
                    }
                    if(calibration_store_photocell3_tolerance_get(id,
                            &saved_tolerance)){
                        photocell3_tolerances[i]=saved_tolerance;
                        saved_photocell_triple_mask|=bit;
                    }
                } else if(calibration_store_photocell2_center_get(id,&saved_center)&&
                          calibration_store_photocell2_tolerance_get(id,
                                &saved_tolerance)){
                    photocell2_centers[i]=saved_center;
                    photocell2_tolerances[i]=saved_tolerance;
                    saved_photocell2_mask|=bit;
                }
            }
        }
        /* Restore saved centers and any mutable tolerances as one transaction,
         * checking them against the profiles in this UF2 and the saved rows. */
        if(saved_mask)
            (void)guard_runtime_set_profile_pair_calibrations_mask(saved_mask,
                means,mean_tolerances,differences,difference_tolerances);
        if(saved_photocell_triple_mask&&
           guard_runtime_triple_photocell_enabled())
            (void)guard_runtime_set_profile_photocell_triple_calibrations_mask(
                saved_photocell_triple_mask,photocell_centers,
                photocell_tolerances,
                (uint16_t)(photocell1_calibrated_mask & saved_photocell_triple_mask),
                photocell2_centers,photocell2_tolerances,
                (uint16_t)(photocell2_calibrated_mask & saved_photocell_triple_mask),
                photocell3_centers,photocell3_tolerances,
                (uint16_t)(photocell3_calibrated_mask & saved_photocell_triple_mask));
        else if(saved_photocell_tolerance_mask)
            (void)guard_runtime_set_profile_photocell_tolerances_mask(
                saved_photocell_tolerance_mask,photocell_tolerances);
        if(!guard_runtime_triple_photocell_enabled()&&saved_photocell_center_mask)
            (void)guard_runtime_set_profile_photocell_centers_mask(
                saved_photocell_center_mask,photocell_centers);
        if(!guard_runtime_triple_photocell_enabled()&&saved_photocell2_mask)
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
void calibration_runtime_init(const AbvmVm *vm){memset(&cal,0,sizeof(cal));reset_drift_capture();reset_adaptive_capture(&photocell_learning);reset_adaptive_capture(&primary_learning);reset_adaptive_capture(&secondary_learning);reset_triple_recovery();drift_pending_mask=0u;drift_persist_attempted=false;photocell_pending_mask=0u;photocell_persist_attempted=false;triple_recovery_pending_mask=0u;triple_recovery_persist_attempted=false;calibration_store_init(vm);apply_saved_light();}
bool calibration_runtime_active(void){return cal.mode!=CAL_MODE_NONE;}
CalibrationMode calibration_runtime_mode(void){return cal.mode;}
static uint8_t light_stage(void){return (uint8_t)(cal.light_slot+1u);}
static void enter_light(void){memset(&cal,0,sizeof(cal));cal.mode=CAL_MODE_LIGHT;cal.phase=PHASE_READY;cal.dual_sensor=guard_runtime_dual_sensor_enabled();cal.light_slot=0u;cal.profile=LIGHT_CALIBRATION_ORDER[0];emit("EVT|CAL|mode=ready|kind=light|dual=%u|stage=1|count=%u|profile=%u|id=%s|seconds=5",cal.dual_sensor?1u:0u,LIGHT_PROFILE_COUNT,cal.profile,guard_runtime_profile_name(cal.profile));}
static void enter_sound(void){memset(&cal,0,sizeof(cal));cal.mode=CAL_MODE_SOUND;cal.phase=PHASE_READY;cal.profile=1u;emit("EVT|SOUNDCAL|mode=ready|id=1|silence=3|sound=30");}
static void exit_mode(void){CalibrationMode old=cal.mode;if(old==CAL_MODE_LIGHT){photocell_sensor_capture_cancel();light_sensor_calibration_cancel();}cal.mode=CAL_MODE_NONE;cal.phase=PHASE_READY;emit("EVT|%s|mode=exited|revision=%lu",old==CAL_MODE_LIGHT?"CAL":"SOUNDCAL",(unsigned long)calibration_store_revision());}
void calibration_runtime_cancel(void){if(cal.mode!=CAL_MODE_NONE)exit_mode();}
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
    uint16_t photocell3_center=0u,photocell3_tolerance=0u;
    bool photocell_calibrated=false,photocell2_calibrated=false;
    bool photocell3_calibrated=false;
    const bool triple=guard_runtime_triple_photocell_enabled();
    const bool photo_captured=guard_runtime_photocell_enabled()&&
        (triple?photocell_sensor_capture_finish_triple(&photocell_center,
                    &photocell2_center,&photocell3_center):
                photocell_sensor_capture_finish_pair(&photocell_center,
                    &photocell2_center));
    if(photo_captured) {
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
        if(triple) {
            uint16_t previous2=0u;
            bool calibrated2=false;
            if(!guard_runtime_get_profile_photocell2_calibration(cal.profile,
                    &previous2,&photocell2_tolerance,&calibrated2)) {
                emit("ERR|CAL|PHOTO-STATE|id=%s",
                     guard_runtime_profile_name(cal.profile));
                return false;
            }
        }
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
        bool saved=false;
        if(triple) {
            uint16_t previous3=0u;
            bool calibrated3=false;
            if(!guard_runtime_get_profile_photocell3_calibration(cal.profile,
                    &previous3,&photocell3_tolerance,&calibrated3)) {
                emit("ERR|CAL|PHOTO-STATE|id=%s",
                     guard_runtime_profile_name(cal.profile));
                return false;
            }
            (void)calibration_store_photocell3_tolerance_get(
                cal.profile,&photocell3_tolerance);
            uint16_t centers3[LIGHT_PROFILE_COUNT]={0};
            uint16_t tolerances3[LIGHT_PROFILE_COUNT]={0};
            centers3[selected]=photocell3_center;
            tolerances3[selected]=photocell3_tolerance;
            saved=calibration_store_photocell_triple_sync(update_mask,
                centers,tolerances,centers2,tolerances2,centers3,tolerances3)&&
                guard_runtime_set_profile_photocell_triple_calibrations_mask(
                    update_mask,centers,tolerances,update_mask,
                    centers2,tolerances2,update_mask,centers3,tolerances3,
                    update_mask);
            photocell3_calibrated=saved;
        } else {
            saved=calibration_store_photocell_pair_sync(update_mask,
                centers,tolerances,centers2,tolerances2)&&
                guard_runtime_set_profile_photocell_pair_calibrations_mask(
                    update_mask,centers,tolerances,centers2,tolerances2);
        }
        if(!saved) {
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
    emit("EVT|CAL|mode=saved|kind=light|dual=1|stage=%u|count=%u|profile=%u|id=%s|lux1=%lu.%lu|lux2=%lu.%lu|mean=%lu.%lu|contrast-tenths=%ld|mean-tolerance-half-tenths=%lu|contrast-tolerance-tenths=%lu|photocell-calibrated=%u|photocell-adc=%u|photocell-tolerance=%u|photocell2-calibrated=%u|photocell2-adc=%u|photocell2-tolerance=%u|photocell3-calibrated=%u|photocell3-adc=%u|photocell3-tolerance=%u|samples=%lu|revision=%lu",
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
         photocell3_calibrated?1u:0u,
         (unsigned)photocell3_center,(unsigned)photocell3_tolerance,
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
void calibration_runtime_service(uint32_t now){service_light();service_sound(now);collect_triple_self_recovery(now);collect_supervised_learning(now);collect_dual_drift(now);persist_pending_drift(now);persist_pending_photocells(now);persist_pending_triple_recovery(now);}
bool calibration_runtime_take_event(char *out,uint32_t size){if(!cal.event_pending||!out||!size)return false;snprintf(out,size,"%s",cal.event);cal.event_pending=false;return true;}
