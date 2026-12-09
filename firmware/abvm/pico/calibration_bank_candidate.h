#ifndef AMS_ABVM_CALIBRATION_BANK_CANDIDATE_H
#define AMS_ABVM_CALIBRATION_BANK_CANDIDATE_H
#include "calibration_store.h"
#include "guard_runtime.h"
/* Diagnostic only: candidate is a snapshot, not permission to apply/start.
 * Caller must exclude concurrent store writers, selectors and initialization.
 * The bank epoch detects bank changes, not ordinary store mutations. */
typedef enum CalibrationCandidateStatus {
    CAL_CANDIDATE_OK = 0,
    CAL_CANDIDATE_BAD_ARGUMENT,
    CAL_CANDIDATE_CONTEXT_UNAVAILABLE,
    CAL_CANDIDATE_INCOMPLETE,
    CAL_CANDIDATE_INVALID,
    CAL_CANDIDATE_PROGRAM_MISMATCH
} CalibrationCandidateStatus;
typedef struct CalibrationBankCandidate {
    ShiftKind shift;
    uint32_t bank_epoch;
    GuardBankCalibration calibration;
} CalibrationBankCandidate;
/* No output changes on failure. An entirely missing center/tolerance pair is
 * uncalibrated; an orphaned or invalid value fails the whole candidate.
 * Does not use program or live Guard values as fallback. */
CalibrationCandidateStatus calibration_bank_candidate_read(CalibrationBankCandidate *out);
/* Experimental composition: day overlays complete stored pairs on the
 * immutable program snapshot; night contains only night store data. No output
 * is changed on failure. It never permits Start, Resume or bank application.
 * Caller must exclude init/mutation/selection. Equal initialized header
 * bindings are required but are not proof of a verified image or provenance. */
CalibrationCandidateStatus calibration_bank_candidate_preview(CalibrationBankCandidate *out);
/* Per-profile diagnostic only: no bank application, pause, alarm or resume.
 * A pair absent from day store may use the immutable day descriptor flag;
 * a partial or invalid stored pair never falls back. Night never uses it.
 * The caller must identify the required profile and exclude concurrent init,
 * bank selection and writes; bank_epoch does not track writes in the bank.
 * On error *out is untouched. Even a complete result is not permission to run. */
typedef enum CalibrationProfilePartStatus {
    CAL_PROFILE_MISSING = 0,
    CAL_PROFILE_COMPLETE,
    CAL_PROFILE_INCOMPLETE,
    CAL_PROFILE_INVALID
} CalibrationProfilePartStatus;
typedef struct CalibrationProfileDiagnostic {
    ShiftKind shift;
    uint32_t bank_epoch;
    uint8_t profile_id;
    CalibrationProfilePartStatus dual;
    CalibrationProfilePartStatus photocell[3];
} CalibrationProfileDiagnostic;
CalibrationCandidateStatus calibration_bank_profile_diagnostic(
    uint8_t profile_id, CalibrationProfileDiagnostic *out);
/* A read-only partial candidate, not an execution permit. Each unavailable,
 * incomplete or invalid part is uncalibrated and never borrows another bank.
 * A complete day descriptor is used only when both stored fields are absent.
 * Caller must serialize store/init/selection; epoch alone cannot detect writes. */
typedef struct CalibrationPartialBankCandidate {
    CalibrationBankCandidate bank;
    CalibrationProfileDiagnostic profiles[9];
} CalibrationPartialBankCandidate;
CalibrationCandidateStatus calibration_bank_candidate_partial_preview(
    CalibrationPartialBankCandidate *out);
#endif
