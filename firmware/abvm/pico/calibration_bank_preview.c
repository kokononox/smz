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

/* Build an isolated, inspectable image without letting a defective field in one
 * row invalidate unrelated rows. Never connect this to execution until its
 * owner can serialize writes and enforce the per-profile runtime interlocks. */
CalibrationCandidateStatus calibration_bank_candidate_partial_preview(
    CalibrationPartialBankCandidate *out) {
    if (!out) return CAL_CANDIDATE_BAD_ARGUMENT;
    CalibrationPartialBankCandidate next;
    memset(&next, 0, sizeof(next));
    next.bank.shift = calibration_store_selected_shift();
    if ((next.bank.shift != SHIFT_DAY && next.bank.shift != SHIFT_NIGHT) ||
        !calibration_store_bank_epoch(&next.bank.bank_epoch))
        return CAL_CANDIDATE_CONTEXT_UNAVAILABLE;
    GuardBankCalibration base;
    memset(&base, 0, sizeof(base));
    if (next.bank.shift == SHIFT_DAY && !guard_runtime_program_calibration(&base))
        return CAL_CANDIDATE_CONTEXT_UNAVAILABLE;
    for (uint8_t id = 1u; id <= 9u; ++id) {
        unsigned i = id - 1u;
        CalibrationProfileDiagnostic *p = &next.profiles[i];
        CalibrationCandidateStatus status = calibration_bank_profile_diagnostic(id, p);
        if (status != CAL_CANDIDATE_OK) return status;
        if (p->shift != next.bank.shift || p->bank_epoch != next.bank.bank_epoch)
            return CAL_CANDIDATE_CONTEXT_UNAVAILABLE;
        GuardBankCalibrationRow *r = &next.bank.calibration.rows[i];
        uint32_t m=0u, mt=0u, dt=0u; int32_t d=0;
        CalibrationCenterStatus cs = calibration_store_dual_center_status(id, &m, &d);
        CalibrationToleranceStatus ts = calibration_store_dual_tolerance_status(id, &mt, &dt);
        if (p->dual == CAL_PROFILE_COMPLETE) {
            if (cs == CAL_CENTER_VALID && ts == CAL_TOLERANCE_VALID) {
                r->dual_calibrated = true;
                r->mean_center_half_tenths=m; r->mean_tolerance_half_tenths=mt;
                r->difference_center_tenths=d; r->difference_tolerance_tenths=dt;
            } else if (cs == CAL_CENTER_ABSENT && ts == CAL_TOLERANCE_ABSENT &&
                       next.bank.shift == SHIFT_DAY && base.rows[i].dual_calibrated) {
                r->dual_calibrated=true;
                r->mean_center_half_tenths=base.rows[i].mean_center_half_tenths;
                r->mean_tolerance_half_tenths=base.rows[i].mean_tolerance_half_tenths;
                r->difference_center_tenths=base.rows[i].difference_center_tenths;
                r->difference_tolerance_tenths=base.rows[i].difference_tolerance_tenths;
            } else return CAL_CANDIDATE_CONTEXT_UNAVAILABLE;
        }
        for (uint8_t j = 0u; j < 3u; ++j) {
            uint16_t center=0u, tolerance=0u;
            cs=calibration_store_photocell_center_status(id,j+1u,&center);
            ts=calibration_store_photocell_tolerance_status(id,j+1u,&tolerance);
            if (p->photocell[j] != CAL_PROFILE_COMPLETE) continue;
            if (cs == CAL_CENTER_VALID && ts == CAL_TOLERANCE_VALID) {
                r->photocell_calibrated[j]=true;
                r->photocell_center[j]=center; r->photocell_tolerance[j]=tolerance;
            } else if (cs == CAL_CENTER_ABSENT && ts == CAL_TOLERANCE_ABSENT &&
                       next.bank.shift == SHIFT_DAY && base.rows[i].photocell_calibrated[j]) {
                r->photocell_calibrated[j]=true;
                r->photocell_center[j]=base.rows[i].photocell_center[j];
                r->photocell_tolerance[j]=base.rows[i].photocell_tolerance[j];
            } else return CAL_CANDIDATE_CONTEXT_UNAVAILABLE;
        }
    }
    uint32_t after;
    if (calibration_store_selected_shift()!=next.bank.shift ||
        !calibration_store_bank_epoch(&after) || after!=next.bank.bank_epoch)
        return CAL_CANDIDATE_CONTEXT_UNAVAILABLE;
    *out=next;
    return CAL_CANDIDATE_OK;
}
