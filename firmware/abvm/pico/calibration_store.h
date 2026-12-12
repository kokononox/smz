#ifndef AMS_ABVM_CALIBRATION_STORE_H
#define AMS_ABVM_CALIBRATION_STORE_H
#include <stdbool.h>
#include <stdint.h>
#include "abvm_vm.h"
#include "shift_identity_runtime.h"
void calibration_store_init(const AbvmVm *vm);
/* Diagnostic binding captured at initialization, not proof of verified image,
 * flash health, or calibrated bank. False before init or without a digest. */
bool calibration_store_program_binding(uint8_t out[32]);
bool calibration_store_select_shift(ShiftKind shift);
ShiftKind calibration_store_selected_shift(void);
/* Volatile token changes on initialization and each bank transition, even
 * when the bank later returns to its prior identity. Not a Flash revision. */
bool calibration_store_bank_epoch(uint32_t *out);
bool calibration_store_light_get(uint8_t profile_id, uint32_t *low_tenths, uint32_t *high_tenths);
bool calibration_store_light_set(uint8_t profile_id, uint32_t low_tenths, uint32_t high_tenths);
bool calibration_store_light_update(uint16_t update_mask, const uint32_t low_tenths[9],
                                    const uint32_t high_tenths[9]);
uint16_t calibration_store_light_tolerance(void);
bool calibration_store_light_center(uint8_t id,uint32_t *center);
bool calibration_store_light_sync(uint16_t mask,const uint32_t lows[9],const uint32_t highs[9],
                                  const uint32_t centers[9],uint16_t tolerance);
bool calibration_store_dual_light_get(uint8_t profile_id,
                                      uint32_t *mean_center_half_tenths,
                                      int32_t *difference_center_tenths);
/* Center classification for safe candidate construction; does not prove
 * calibration provenance. Numeric outputs change only on VALID. */
typedef enum CalibrationCenterStatus {
    CAL_CENTER_BAD_ARGUMENT = 0,
    CAL_CENTER_ABSENT,
    CAL_CENTER_INVALID,
    CAL_CENTER_VALID
} CalibrationCenterStatus;
CalibrationCenterStatus calibration_store_dual_center_status(
    uint8_t profile_id, uint32_t *mean_center_half_tenths,
    int32_t *difference_center_tenths);
CalibrationCenterStatus calibration_store_photocell_center_status(
    uint8_t profile_id, uint8_t channel, uint16_t *adc_center);
/* Classification only: ABSENT is not proof of legacy provenance or permission
 * to use a fallback. Values are written only on VALID. BAD_ARGUMENT covers
 * invalid profile/channel and null outputs, separately from corrupt data. */
typedef enum CalibrationToleranceStatus {
    CAL_TOLERANCE_BAD_ARGUMENT = 0,
    CAL_TOLERANCE_ABSENT,
    CAL_TOLERANCE_INVALID,
    CAL_TOLERANCE_VALID
} CalibrationToleranceStatus;
CalibrationToleranceStatus calibration_store_dual_tolerance_status(
    uint8_t profile_id, uint32_t *mean_tolerance_half_tenths,
    uint32_t *difference_tolerance_tenths);
/* channel is 1, 2 or 3. */
CalibrationToleranceStatus calibration_store_photocell_tolerance_status(
    uint8_t profile_id, uint8_t channel, uint16_t *adc_tolerance);
bool calibration_store_dual_light_tolerance_get(
    uint8_t profile_id, uint32_t *mean_tolerance_half_tenths,
    uint32_t *difference_tolerance_tenths);
bool calibration_store_dual_light_sync(uint16_t mask,
                                       const uint32_t mean_centers_half_tenths[9],
                                       const uint32_t mean_tolerances_half_tenths[9],
                                       const int32_t difference_centers_tenths[9],
                                       const uint32_t difference_tolerances_tenths[9]);
bool calibration_store_dual_light_experiment_sync(
    uint16_t mask, const uint32_t mean_centers_half_tenths[9],
    const uint32_t mean_tolerances_half_tenths[9],
    const int32_t difference_centers_tenths[9],
    const uint32_t difference_tolerances_tenths[9],
    const uint16_t photocell_adc_tolerances[9]);
bool calibration_store_photocell_center_get(uint8_t profile_id,
                                             uint16_t *adc_center);
bool calibration_store_photocell_tolerance_get(uint8_t profile_id,
                                                uint16_t *adc_tolerance);
bool calibration_store_photocell_sync(uint16_t mask,
                                      const uint16_t adc_centers[9],
                                      const uint16_t adc_tolerances[9]);
bool calibration_store_photocell2_center_get(uint8_t profile_id,
                                              uint16_t *adc_center);
bool calibration_store_photocell2_tolerance_get(uint8_t profile_id,
                                                 uint16_t *adc_tolerance);
bool calibration_store_photocell3_center_get(uint8_t profile_id,
                                              uint16_t *adc_center);
bool calibration_store_photocell3_tolerance_get(uint8_t profile_id,
                                                 uint16_t *adc_tolerance);
bool calibration_store_photocell_triple_sync(
    uint16_t mask, const uint16_t adc_centers[9],
    const uint16_t adc_tolerances[9], const uint16_t adc_centers2[9],
    const uint16_t adc_tolerances2[9], const uint16_t adc_centers3[9],
    const uint16_t adc_tolerances3[9]);
bool calibration_store_dual_light_triple_sync(
    uint16_t mask, const uint32_t mean_centers_half_tenths[9],
    const uint32_t mean_tolerances_half_tenths[9],
    const int32_t difference_centers_tenths[9],
    const uint32_t difference_tolerances_tenths[9],
    const uint16_t photocell1_centers[9],
    const uint16_t photocell1_tolerances[9],
    uint16_t photocell1_calibrated_mask,
    const uint16_t photocell2_centers[9],
    const uint16_t photocell2_tolerances[9],
    uint16_t photocell2_calibrated_mask,
    const uint16_t photocell3_centers[9],
    const uint16_t photocell3_tolerances[9],
    uint16_t photocell3_calibrated_mask);
bool calibration_store_photocell_pair_sync(
    uint16_t mask, const uint16_t adc_centers[9],
    const uint16_t adc_tolerances[9], const uint16_t adc_centers2[9],
    const uint16_t adc_tolerances2[9]);
bool calibration_store_photocell_tolerance_sync(
    uint16_t mask, const uint16_t adc_tolerances[9]);
bool calibration_store_sound_get(uint16_t profile_id, uint16_t *threshold, uint16_t *minimum_ms);
bool calibration_store_sound_set(uint16_t profile_id, uint16_t threshold, uint16_t minimum_ms,
                                 uint16_t silence_max, uint16_t sound_peak);
bool calibration_store_cycle_armed(void);
uint8_t calibration_store_cycle_count(void);
bool calibration_store_cycle_arm_next(uint8_t maximum);
bool calibration_store_cycle_clear_armed(void);
/* A session, not a restart: the marker has to outlive the round it belongs to,
 * because a power cut in the middle of a round is exactly the case a boot has to
 * recognise.  `cycle_arm_next` only marks the restart window, so the round itself
 * is marked here and cleared by every terminal path. */
bool calibration_store_cycle_mark_live(void);
bool calibration_store_cycle_reset(void);
uint8_t calibration_store_shift_attempts(void);
uint8_t calibration_store_shift_target(void);
bool calibration_store_shift_begin(uint8_t target,uint8_t maximum);
bool calibration_store_shift_complete(void);
bool calibration_store_shift_clear(void);
/* Durable fail-closed marker for a round that ended in an inter-shift gap.
 * origin may be SHIFT_GLOBAL when the host identity or clock was unknown. */
bool calibration_store_handoff_wait_set(ShiftKind origin);
bool calibration_store_handoff_wait_clear(void);
bool calibration_store_handoff_wait_unknown(void);
bool calibration_store_handoff_bind_target(ShiftKind target);
ShiftKind calibration_store_handoff_bound_target(void);
bool calibration_store_handoff_wait_pending(void);
ShiftKind calibration_store_handoff_wait_origin(void);
/* Shift-wake state.  The Pico owns no battery-backed clock, so the monotonic
 * wake deadline itself cannot be persisted: what is persisted is the decision
 * the board needs after a reset (was the host asleep, was a wake still owed, how
 * many bounded recovery pulses were spent) plus the window start it was aiming
 * at, which keeps the boot log readable. */
typedef struct WakeStoreState {
    bool host_asleep;
    bool pending;
    uint8_t recovery_attempts;
    uint16_t next_start;
    /* The longest cold start this board has watched this machine take to put its
     * USB up, in seconds; 0 means nothing has been measured yet.  A host that is
     * still in POST looks exactly like a host that is off -- nothing of ours is
     * on its bus either way -- so the power-button line waits this out instead of
     * pressing a button into a running POST.  It is the machine's own number, not
     * a vendor's, so the same firmware holds back on any of them. */
    uint16_t host_boot_s;
} WakeStoreState;
bool calibration_store_wake_get(WakeStoreState *state);
bool calibration_store_wake_set(const WakeStoreState *state);
bool calibration_store_wake_recovery_reset(void);
uint32_t calibration_store_revision(void);
#endif
