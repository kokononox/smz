#ifndef AMS_ABVM_GUARD_RUNTIME_H
#define AMS_ABVM_GUARD_RUNTIME_H

#include <stdbool.h>
#include <stdint.h>
#include "abvm_vm.h"

typedef enum GuardRuntimeEventType {
    GUARD_EVENT_NONE = 0,
    GUARD_EVENT_STATE = 1,
    GUARD_EVENT_ROUTE = 2,
    GUARD_EVENT_DENIED = 3,
    GUARD_EVENT_FAULT = 4,
    GUARD_EVENT_WATCHDOG_TRIPPED = 5,
    GUARD_EVENT_PHOTOCELL_TRIPPED = 6,
    GUARD_EVENT_LIGHT_RANGE_RECOVERY = 7,
    GUARD_EVENT_REQUIRED_CALIBRATION_MISSING = 8,
} GuardRuntimeEventType;

typedef struct GuardRuntimeEvent {
    uint8_t type;
    uint8_t profile_id;
    uint8_t stage;
    uint8_t context;
    uint16_t route_id;
    uint32_t lux_tenths;
    bool dual_sensor;
    uint32_t lux1_tenths;
    uint32_t lux2_tenths;
    int32_t difference_tenths;
    const char *reason;
} GuardRuntimeEvent;

bool guard_runtime_init(const AbvmVm *vm);
/* Complete calibration replacement for the triple-photocell Guard. Rows are
 * indexed by profile ID minus one, regardless of descriptor ordering. Missing
 * entries are explicitly uncalibrated; their numeric inputs are ignored.
 * This is not a bank selector and does not authorize Start or Resume. */
typedef struct GuardBankCalibrationRow {
    bool dual_calibrated;
    uint32_t mean_center_half_tenths, mean_tolerance_half_tenths;
    int32_t difference_center_tenths;
    uint32_t difference_tolerance_tenths;
    bool photocell_calibrated[3];
    uint16_t photocell_center[3], photocell_tolerance[3];
} GuardBankCalibrationRow;
typedef struct GuardBankCalibration {
    GuardBankCalibrationRow rows[9];
} GuardBankCalibration;
/* Immutable descriptor calibration, before store overlays. Snapshot is
 * indexed by profile id; uncalibrated flags remain uncalibrated. Diagnostic
 * only, never proof that a program is compatible with a store or bank. */
bool guard_runtime_program_calibration(GuardBankCalibration *out);
/* Header digest captured only after a valid triple Guard initialization.
 * This does not verify the image or establish eligibility to run. */
bool guard_runtime_program_binding(uint8_t out[32]);
/* Immutable tolerances from the currently initialized triple-sensor program,
 * captured before any persisted calibration overlay. Indexed by profile ID,
 * not descriptor order. This is provenance for a future legacy migration,
 * not evidence of calibration or permission to use another bank's centers. */
typedef struct GuardProgramTolerances {
    uint32_t mean_half_tenths, difference_tenths;
    uint16_t photocell_adc[3];
} GuardProgramTolerances;
bool guard_runtime_program_tolerances(uint8_t profile_id,
                                      GuardProgramTolerances *out);
/* All rows validate before any replacement. Only when Guard is stopped;
 * failed calls leave calibration and its epoch unchanged. Caller must ensure
 * no concurrent access and independently gate VM, bank selection and errors. */
bool guard_runtime_replace_bank_calibration(const GuardBankCalibration *bank);

bool guard_runtime_available(void);
bool guard_runtime_start(uint32_t now);
bool guard_runtime_start_after_restart(uint32_t now);
void guard_runtime_stop(void);
bool guard_runtime_pause(void);
bool guard_runtime_resume(void);
void guard_runtime_service(AbvmVm *vm, uint32_t now);
void guard_runtime_set_input_locked(bool locked);
void guard_runtime_observe(AbvmVm *vm, uint32_t lux_tenths, uint32_t now);
void guard_runtime_observe_pair(AbvmVm *vm, uint32_t lux1_tenths,
                                uint32_t lux2_tenths, uint32_t now);
/* Legacy one-LDR entry point; it cannot trigger joint photocell adjudication. */
void guard_runtime_observe_pair_with_photocell(AbvmVm *vm,
    uint32_t lux1_tenths, uint32_t lux2_tenths, bool photocell_valid,
    uint16_t photocell_adc, uint32_t now);
void guard_runtime_observe_pair_with_photocells(AbvmVm *vm,
    uint32_t lux1_tenths, uint32_t lux2_tenths,
    bool photocell1_valid, uint16_t photocell1_adc,
    bool photocell2_valid, uint16_t photocell2_adc, uint32_t now);
void guard_runtime_observe_pair_with_triple_photocells(AbvmVm *vm,
    uint32_t lux1_tenths, uint32_t lux2_tenths,
    bool photocell1_valid, uint16_t photocell1_adc,
    bool photocell2_valid, uint16_t photocell2_adc,
    bool photocell3_valid, uint16_t photocell3_adc, uint32_t now);
bool guard_runtime_route_complete(AbvmVm *vm, uint16_t route_id, uint32_t now);
bool guard_runtime_take_event(GuardRuntimeEvent *event);
bool guard_runtime_dual_sensor_enabled(void);
bool guard_runtime_photocell_enabled(void);
bool guard_runtime_triple_photocell_enabled(void);
/* Diagnostic only: with two or more paired-BH candidates, report a
 * structurally insufficient number of fully calibrated photocell channels.
 * A channel is complete only when calibrated for every candidate. A true
 * return does not identify the scene or prove that calibration is the only
 * problem; this does not inspect freshness, electrical health, or control the
 * VM, pause, alarm, or authorize resume. Outputs are cleared on false. */
bool guard_runtime_photocell_candidate_calibration_gap(
    uint32_t lux1_tenths, uint32_t lux2_tenths,
    uint16_t *candidate_mask, uint8_t *incomplete_channels);
bool guard_runtime_dual_sensor_ready(uint32_t now);
/* Read-only five-channel snapshot for future recovery integration. The five
 * timestamps are actual per-channel sample times (BH1, BH2, LDR1..3), not
 * poll times. LDR values are driver rolling averages; timestamps mark their
 * latest updates, not the acquisition of every constituent sample. False
 * clears *out. Does not classify, check alarm/interlocks, change calibration,
 * or authorize resume. */
typedef struct GuardOpticalSnapshot {
    uint32_t lux_tenths[2];
    uint16_t photocell_adc[3];
    uint32_t sample_at[5];
} GuardOpticalSnapshot;
bool guard_runtime_capture_optical_snapshot(uint32_t now, uint32_t max_age_ms,
    uint32_t max_skew_ms, GuardOpticalSnapshot *out);
/* Diagnostic only: snapshot acquisition and live Guard calibration scene evidence.
 * It does not validate electrical health, bank/generation, timing stability,
 * unrelated faults, or grant resume/repair. Missing calibration is never a
 * negative vote; unknown scenes can still mimic a known signature. */
typedef enum GuardReturnScene {
    GUARD_RETURN_SCENE_UNAVAILABLE = 0,
    GUARD_RETURN_SCENE_AMBIGUOUS,
    GUARD_RETURN_SCENE_PREVIOUS,
    GUARD_RETURN_SCENE_OTHER
} GuardReturnScene;
GuardReturnScene guard_runtime_assess_return_scene(uint8_t previous_profile,
    uint32_t now, uint32_t max_age_ms, uint32_t max_skew_ms,
    GuardOpticalSnapshot *out);
/* Volatile RAM-calibration change token; false until initialized or on
 * exhaustion. It does not identify a bank, prove Flash parity, or authorize
 * recovery. Any accepted calibration setter (even a no-op) advances it. */
bool guard_runtime_calibration_epoch(uint32_t *out);
uint16_t guard_runtime_dual_calibration_mask(void);
uint16_t guard_runtime_photocell_calibration_mask(void);
bool guard_runtime_profile_pair_calibrated(uint8_t profile_id);
bool guard_runtime_get_profile_pair_calibration(uint8_t profile_id,
    uint32_t *mean_center_half_tenths, uint32_t *mean_tolerance_half_tenths,
    int32_t *difference_center_tenths, uint32_t *difference_tolerance_tenths);
bool guard_runtime_get_profile_photocell_calibration(uint8_t profile_id,
    uint16_t *adc_center, uint16_t *adc_tolerance, bool *calibrated);
bool guard_runtime_get_profile_photocell2_calibration(uint8_t profile_id,
    uint16_t *adc_center, uint16_t *adc_tolerance, bool *calibrated);
bool guard_runtime_get_profile_photocell3_calibration(uint8_t profile_id,
    uint16_t *adc_center, uint16_t *adc_tolerance, bool *calibrated);
/* Supervised-learning gates: each returns true only for a unique profile. */
bool guard_runtime_profile_matches_primary(uint8_t profile_id,
                                           uint32_t lux1_tenths);
bool guard_runtime_profile_matches_secondary(uint8_t profile_id,
                                             uint32_t lux2_tenths);
uint8_t guard_runtime_unique_primary_profile(uint32_t lux1_tenths);
uint8_t guard_runtime_unique_secondary_profile(uint32_t lux2_tenths);
bool guard_runtime_profile_matches_photocells(uint8_t profile_id,
    uint16_t photocell1_adc, uint16_t photocell2_adc);
bool guard_runtime_profile_matches_photocell_channel(uint8_t profile_id,
    uint8_t channel, uint16_t adc);
bool guard_runtime_set_profile_photocell_pair_calibrations_mask(
    uint16_t update_mask, const uint16_t photocell1_centers[9],
    const uint16_t photocell1_tolerances[9],
    const uint16_t photocell2_centers[9],
    const uint16_t photocell2_tolerances[9]);
bool guard_runtime_set_profile_photocell_triple_calibrations_mask(
    uint16_t update_mask,
    const uint16_t photocell1_centers[9],
    const uint16_t photocell1_tolerances[9],
    uint16_t photocell1_calibrated_mask,
    const uint16_t photocell2_centers[9],
    const uint16_t photocell2_tolerances[9],
    uint16_t photocell2_calibrated_mask,
    const uint16_t photocell3_centers[9],
    const uint16_t photocell3_tolerances[9],
    uint16_t photocell3_calibrated_mask);
bool guard_runtime_set_profile_photocell_centers_mask(
    uint16_t update_mask, const uint16_t adc_centers[9]);
bool guard_runtime_set_profile_photocell_tolerances_mask(
    uint16_t update_mask, const uint16_t adc_tolerances[9]);
bool guard_runtime_set_profile_photocell2_calibrations_mask(
    uint16_t update_mask, const uint16_t adc_centers[9],
    const uint16_t adc_tolerances[9]);
bool guard_runtime_validate_profile_pair_centers_mask(
    uint16_t calibrated_mask,
    const uint32_t mean_centers_half_tenths[9],
    const int32_t difference_centers_tenths[9]);
bool guard_runtime_validate_profile_pair_centers(
    const uint32_t mean_centers_half_tenths[9],
    const int32_t difference_centers_tenths[9]);
bool guard_runtime_validate_profile_pair_calibrations_mask(
    uint16_t calibrated_mask,
    const uint32_t mean_centers_half_tenths[9],
    const uint32_t mean_tolerances_half_tenths[9],
    const int32_t difference_centers_tenths[9],
    const uint32_t difference_tolerances_tenths[9]);
/* Bounds-only check for stored measurements; overlaps remain runtime candidates. */
bool guard_runtime_validate_profile_pair_calibration_values_mask(
    uint16_t calibrated_mask,
    const uint32_t mean_centers_half_tenths[9],
    const uint32_t mean_tolerances_half_tenths[9],
    const int32_t difference_centers_tenths[9],
    const uint32_t difference_tolerances_tenths[9]);
bool guard_runtime_validate_profile_pair_center(uint8_t profile_id,
    uint32_t mean_center_half_tenths, int32_t difference_center_tenths);
bool guard_runtime_set_profile_pair_centers_mask(uint16_t update_mask,
    const uint32_t mean_centers_half_tenths[9],
    const int32_t difference_centers_tenths[9]);
bool guard_runtime_set_profile_pair_calibrations_mask(uint16_t update_mask,
    const uint32_t mean_centers_half_tenths[9],
    const uint32_t mean_tolerances_half_tenths[9],
    const int32_t difference_centers_tenths[9],
    const uint32_t difference_tolerances_tenths[9]);
bool guard_runtime_set_profile_pair_centers_batch(
    const uint32_t mean_centers_half_tenths[9],
    const int32_t difference_centers_tenths[9]);
bool guard_runtime_set_profile_pair_centers(uint8_t profile_id,
    uint32_t mean_center_half_tenths, int32_t difference_center_tenths);
bool guard_runtime_running(void);
bool guard_runtime_paused(void);
bool guard_runtime_watchdog_tripped(void);
/* Required ordered profile missing its BH pair calibration; zero otherwise. */
uint8_t guard_runtime_missing_calibration_profile(void);
bool guard_runtime_light_range_recovery_pending(void);
bool guard_runtime_photocell_tripped(void);
bool guard_runtime_photocells_recovered(void);
bool guard_runtime_photocell_threshold_enabled(void);
uint16_t guard_runtime_photocell_disconnect_threshold(void);
uint8_t guard_runtime_photocell_trip_channel(void);
uint16_t guard_runtime_photocell_trip_adc(void);
bool guard_runtime_photocells_ready(uint32_t now, uint8_t *bad_channel,
                                    uint16_t *bad_adc);
void guard_runtime_photocell_safety_service(AbvmVm *vm, uint32_t now);
uint8_t guard_runtime_active_profile(void);
uint8_t guard_runtime_stage(void);
uint8_t guard_runtime_expected_profile(void);
uint32_t guard_runtime_stage_elapsed(uint32_t now);
uint32_t guard_runtime_watchdog_timeout_ms(void);
uint8_t guard_runtime_calibration_cue(uint8_t profile_id);
bool guard_runtime_calibration_pattern(uint8_t profile_id, uint16_t hz[8],
    uint16_t duration_ms[8], uint16_t gap_ms[8], uint8_t *count,
    uint8_t *volume, uint8_t *envelope);
bool guard_runtime_calibration_style(uint8_t profile_id, uint8_t *volume,
                                     uint8_t *envelope);
bool guard_runtime_buzzer_cue(uint8_t cue_id, uint16_t hz[8],
    uint16_t duration_ms[8], uint16_t gap_ms[8], uint8_t *count,
    uint8_t *volume, uint8_t *envelope);
const char *guard_runtime_profile_name(uint8_t profile_id);
bool guard_runtime_get_profile_range(uint8_t profile_id, uint32_t *low_tenths,
                                     uint32_t *high_tenths);
bool guard_runtime_profile_matches(uint8_t profile_id, uint32_t lux_tenths);
bool guard_runtime_profile_matches_pair(uint8_t profile_id,
                                        uint32_t lux1_tenths,
                                        uint32_t lux2_tenths);
bool guard_runtime_set_profile_range(uint8_t profile_id, uint32_t low_tenths, uint32_t high_tenths);

#endif

