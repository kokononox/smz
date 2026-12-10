#include "calibration_bank_install.h"
#include "calibration_bank_candidate.h"

bool calibration_bank_install_selected(ShiftKind requested) {
    if ((requested != SHIFT_DAY && requested != SHIFT_NIGHT) ||
        calibration_store_selected_shift() != requested ||
        guard_runtime_running() || guard_runtime_paused()) return false;
    CalibrationPartialBankCandidate candidate;
    if (calibration_bank_candidate_partial_preview(&candidate) != CAL_CANDIDATE_OK ||
        candidate.bank.shift != requested) return false;
    uint32_t epoch;
    if (!calibration_store_bank_epoch(&epoch) || epoch != candidate.bank.bank_epoch ||
        calibration_store_selected_shift() != requested) return false;
    return guard_runtime_replace_bank_calibration(&candidate.bank.calibration);
}
