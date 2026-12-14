#ifndef AMS_ABVM_CALIBRATION_STORE_H
#define AMS_ABVM_CALIBRATION_STORE_H
#include <stdbool.h>
#include <stdint.h>
#include "abvm_vm.h"
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB && \
    (!defined(ABVM_HOST_ONLY_TEST) || !ABVM_HOST_ONLY_TEST || \
     !defined(ABVM_ALPHA_ANCHOR_STORE_LAB) || !ABVM_ALPHA_ANCHOR_STORE_LAB || \
     !defined(ABVM_ALPHA_RECAL_INTERLOCK_LAB) || !ABVM_ALPHA_RECAL_INTERLOCK_LAB)
#error "Persistent recalibration experiment requires host-only anchor and interlock labs"
#endif
void calibration_store_init(const AbvmVm *vm);
#if defined(ABVM_ALPHA_ANCHOR_STORE_LAB) && ABVM_ALPHA_ANCHOR_STORE_LAB
#if !defined(ABVM_HOST_ONLY_TEST) || !ABVM_HOST_ONLY_TEST
#error "Anchor storage experiment is host-only"
#endif
bool alpha_anchor_store_get(uint8_t id,bool second,uint32_t *anchor);
bool alpha_anchor_store_manual(uint8_t id,uint32_t c1,uint32_t t1,uint32_t c2,uint32_t t2);
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
uint16_t alpha_anchor_recal_mask(void);
uint16_t alpha_anchor_recovery_mask(void);
bool alpha_anchor_recovery_begin(uint8_t id,bool second);
bool alpha_anchor_recovery_commit(uint8_t id,bool second,uint32_t center);
bool alpha_anchor_recovery_abort(uint8_t id,bool second);
/* Host-only runtime path: commit a bounded center after Guard has stopped.
 * Unlike begin/commit, this does not write flash before sampling starts. */
bool alpha_anchor_recovery_save(uint8_t id,bool second,uint32_t center);
bool alpha_anchor_recal_require(uint8_t id);
#endif
#endif
/* Independent sensor data is optional and separate from legacy pair axes. */
bool calibration_store_independent_get(uint8_t id,bool second,
                                       uint32_t *center,uint32_t *tolerance);
bool calibration_store_independent_sync(uint16_t mask1,uint16_t mask2,
    const uint32_t center1[9],const uint32_t tolerance1[9],
    const uint32_t center2[9],const uint32_t tolerance2[9]);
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
/* Persistent Alpha-only manual-recalibration interlock. Profile 0 means that
 * the affected position could not be identified; profiles 1..9 map to bits
 * 0..8. A successful manual calibration clears its profile bit and the
 * unidentified-position bit, but leaves every other profile bit intact. */
#define CALIBRATION_RECAL_UNKNOWN_PROFILE 0u
uint16_t calibration_store_recal_required_mask(void);
bool calibration_store_recal_required_mark(uint8_t profile_id);
bool calibration_store_recal_required_clear(uint8_t profile_id);
uint32_t calibration_store_revision(void);
#endif
