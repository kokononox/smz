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
    GUARD_EVENT_SENSOR_INTERLOCK = 6,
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
bool guard_runtime_available(void);
#if defined(ABVM_ALPHA_RECAL_INTERLOCK_LAB) && ABVM_ALPHA_RECAL_INTERLOCK_LAB
#if !defined(ABVM_HOST_ONLY_TEST) || !ABVM_HOST_ONLY_TEST
#error "Recalibration interlock experiment is host-only"
#endif
void guard_runtime_lab_anchor_rejected(uint8_t profile);
void guard_runtime_lab_anchor_recalibrated(uint8_t profile);
#endif
#if defined(ABVM_ALPHA_START_PREFLIGHT_LAB) && ABVM_ALPHA_START_PREFLIGHT_LAB && defined(ABVM_HOST_ONLY_TEST) && ABVM_HOST_ONLY_TEST
/* Host-only decision probe; not an actuator lock. */
bool guard_runtime_alpha_lab_scene_ready(uint32_t now);
#endif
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
bool guard_runtime_route_complete(AbvmVm *vm, uint16_t route_id, uint32_t now);
bool guard_runtime_take_event(GuardRuntimeEvent *event);
bool guard_runtime_dual_sensor_enabled(void);
bool guard_runtime_photocell_enabled(void);
bool guard_runtime_dual_sensor_ready(uint32_t now);
/* True only when all nine independent positions are calibrated on both axes.
 * Partial calibration can start; this function is a completeness indicator. */
bool guard_runtime_alpha_independent_ready(void);
/* Experimental diagnostic only; never use as a safety authorization. */
uint8_t guard_runtime_alpha_joint_probe(uint32_t primary_tenths,
                                        uint32_t secondary_tenths);
uint16_t guard_runtime_independent_calibration_mask(bool secondary);
uint16_t guard_runtime_independent_axis_matches(bool secondary,
                                                uint32_t lux_tenths);
bool guard_runtime_get_profile_independent_calibration(uint8_t profile_id,
    bool secondary, uint32_t *center_tenths, uint32_t *tolerance_tenths,
    bool *calibrated);
bool guard_runtime_validate_independent_calibrations_mask(
    uint16_t mask1, const uint32_t centers1[9],
    const uint32_t tolerances1[9], uint16_t mask2,
    const uint32_t centers2[9], const uint32_t tolerances2[9]);
bool guard_runtime_set_independent_calibrations_mask(
    uint16_t mask1, const uint32_t centers1[9],
    const uint32_t tolerances1[9], uint16_t mask2,
    const uint32_t centers2[9], const uint32_t tolerances2[9]);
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
/* Supervised-learning gates: each returns true only for a unique profile. */
bool guard_runtime_profile_matches_primary(uint8_t profile_id,
                                           uint32_t lux1_tenths);
bool guard_runtime_profile_matches_secondary(uint8_t profile_id,
                                             uint32_t lux2_tenths);
uint8_t guard_runtime_unique_primary_profile(uint32_t lux1_tenths);
uint8_t guard_runtime_unique_secondary_profile(uint32_t lux2_tenths);
bool guard_runtime_profile_matches_photocells(uint8_t profile_id,
    uint16_t photocell1_adc, uint16_t photocell2_adc);
bool guard_runtime_set_profile_photocell_pair_calibrations_mask(
    uint16_t update_mask, const uint16_t photocell1_centers[9],
    const uint16_t photocell1_tolerances[9],
    const uint16_t photocell2_centers[9],
    const uint16_t photocell2_tolerances[9]);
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

