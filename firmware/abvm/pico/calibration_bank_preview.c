#include "calibration_bank_candidate.h"
#include <string.h>

/* Purely diagnostic. The strict read refuses orphaned/invalid stored values
 * before any descriptor overlay, so a missing tolerance is never guessed. */
CalibrationCandidateStatus calibration_bank_candidate_preview(CalibrationBankCandidate *out) {
    if (!out) return CAL_CANDIDATE_BAD_ARGUMENT;
    uint8_t guard_binding[32], store_binding[32];
    if (!guard_runtime_program_binding(guard_binding) ||
        !calibration_store_program_binding(store_binding))
        return CAL_CANDIDATE_CONTEXT_UNAVAILABLE;
    if (memcmp(guard_binding, store_binding, sizeof(guard_binding)) != 0)
        return CAL_CANDIDATE_PROGRAM_MISMATCH;
    CalibrationBankCandidate stored;
    CalibrationCandidateStatus status = calibration_bank_candidate_read(&stored);
    if (status != CAL_CANDIDATE_OK) return status;
    if (stored.shift == SHIFT_NIGHT) {
        *out = stored;
        return CAL_CANDIDATE_OK;
    }
    GuardBankCalibration program;
    if (!guard_runtime_program_calibration(&program))
        return CAL_CANDIDATE_CONTEXT_UNAVAILABLE;
    for (unsigned i = 0u; i < 9u; ++i) {
        const GuardBankCalibrationRow *s = &stored.calibration.rows[i];
        GuardBankCalibrationRow *p = &program.rows[i];
        if (s->dual_calibrated) {
            p->dual_calibrated = true;
            p->mean_center_half_tenths = s->mean_center_half_tenths;
            p->mean_tolerance_half_tenths = s->mean_tolerance_half_tenths;
            p->difference_center_tenths = s->difference_center_tenths;
            p->difference_tolerance_tenths = s->difference_tolerance_tenths;
        }
        for (unsigned j = 0u; j < 3u; ++j) {
            if (s->photocell_calibrated[j]) {
                p->photocell_calibrated[j] = true;
                p->photocell_center[j] = s->photocell_center[j];
                p->photocell_tolerance[j] = s->photocell_tolerance[j];
            }
        }
    }
    uint32_t after;
    if (calibration_store_selected_shift() != stored.shift ||
        !calibration_store_bank_epoch(&after) || after != stored.bank_epoch)
        return CAL_CANDIDATE_CONTEXT_UNAVAILABLE;
    stored.calibration = program;
    *out = stored;
    return CAL_CANDIDATE_OK;
}
