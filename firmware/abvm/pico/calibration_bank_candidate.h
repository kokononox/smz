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
    CAL_CANDIDATE_INVALID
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
#endif
