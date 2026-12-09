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

/* Read only the requested profile; a bad unrelated row must not trigger an
 * early per-profile alarm. Binding is only a header comparison, not trust. */
static CalibrationProfilePartStatus profile_part_status(
    CalibrationCenterStatus c, CalibrationToleranceStatus t, bool day_base) {
    if (c == CAL_CENTER_BAD_ARGUMENT || t == CAL_TOLERANCE_BAD_ARGUMENT ||
        c == CAL_CENTER_INVALID || t == CAL_TOLERANCE_INVALID)
        return CAL_PROFILE_INVALID;
    if (c == CAL_CENTER_VALID && t == CAL_TOLERANCE_VALID)
        return CAL_PROFILE_COMPLETE;
    if (c == CAL_CENTER_ABSENT && t == CAL_TOLERANCE_ABSENT)
        return day_base ? CAL_PROFILE_COMPLETE : CAL_PROFILE_MISSING;
    return CAL_PROFILE_INCOMPLETE;
}
CalibrationCandidateStatus calibration_bank_profile_diagnostic(
    uint8_t profile_id, CalibrationProfileDiagnostic *out) {
    if (!out || profile_id < 1u || profile_id > 9u)
        return CAL_CANDIDATE_BAD_ARGUMENT;
    uint8_t guard_binding[32], store_binding[32];
    if (!guard_runtime_program_binding(guard_binding) ||
        !calibration_store_program_binding(store_binding))
        return CAL_CANDIDATE_CONTEXT_UNAVAILABLE;
    if (memcmp(guard_binding, store_binding, sizeof(guard_binding)))
        return CAL_CANDIDATE_PROGRAM_MISMATCH;
    CalibrationProfileDiagnostic result = {0};
    result.profile_id = profile_id;
    result.shift = calibration_store_selected_shift();
    if ((result.shift != SHIFT_DAY && result.shift != SHIFT_NIGHT) ||
        !calibration_store_bank_epoch(&result.bank_epoch))
        return CAL_CANDIDATE_CONTEXT_UNAVAILABLE;
    GuardBankCalibration program;
    if (result.shift == SHIFT_DAY && !guard_runtime_program_calibration(&program))
        return CAL_CANDIDATE_CONTEXT_UNAVAILABLE;
    uint32_t m, mt, dt; int32_t d;
    CalibrationCenterStatus c = calibration_store_dual_center_status(profile_id, &m, &d);
    CalibrationToleranceStatus t = calibration_store_dual_tolerance_status(profile_id, &mt, &dt);
    result.dual = profile_part_status(c, t, result.shift == SHIFT_DAY &&
                                      program.rows[profile_id-1u].dual_calibrated);
    for (uint8_t i = 0u; i < 3u; ++i) {
        uint16_t center, tolerance;
        c = calibration_store_photocell_center_status(profile_id, i+1u, &center);
        t = calibration_store_photocell_tolerance_status(profile_id, i+1u, &tolerance);
        result.photocell[i] = profile_part_status(c, t, result.shift == SHIFT_DAY &&
                     program.rows[profile_id-1u].photocell_calibrated[i]);
    }
    uint32_t after;
    if (calibration_store_selected_shift() != result.shift ||
        !calibration_store_bank_epoch(&after) || after != result.bank_epoch)
        return CAL_CANDIDATE_CONTEXT_UNAVAILABLE;
    *out = result;
    return CAL_CANDIDATE_OK;
}
