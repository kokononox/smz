#include "calibration_bank_candidate.h"
#include <string.h>
CalibrationCandidateStatus calibration_bank_candidate_read(CalibrationBankCandidate *out){
    if(!out)return CAL_CANDIDATE_BAD_ARGUMENT;
    CalibrationBankCandidate next;memset(&next,0,sizeof(next));
    next.shift=calibration_store_selected_shift();
    if((next.shift!=SHIFT_DAY&&next.shift!=SHIFT_NIGHT)||
       !calibration_store_bank_epoch(&next.bank_epoch))
        return CAL_CANDIDATE_CONTEXT_UNAVAILABLE;
    for(uint8_t i=0u;i<9u;++i){
        GuardBankCalibrationRow *r=&next.calibration.rows[i];
        uint8_t id=(uint8_t)(i+1u);
        CalibrationCenterStatus cs=calibration_store_dual_center_status(id,
            &r->mean_center_half_tenths,&r->difference_center_tenths);
        CalibrationToleranceStatus ts=calibration_store_dual_tolerance_status(id,
            &r->mean_tolerance_half_tenths,&r->difference_tolerance_tenths);
        if(cs==CAL_CENTER_BAD_ARGUMENT||ts==CAL_TOLERANCE_BAD_ARGUMENT||
           cs==CAL_CENTER_INVALID||ts==CAL_TOLERANCE_INVALID)return CAL_CANDIDATE_INVALID;
        if((cs==CAL_CENTER_VALID)!=(ts==CAL_TOLERANCE_VALID))return CAL_CANDIDATE_INCOMPLETE;
        r->dual_calibrated=(cs==CAL_CENTER_VALID);
        for(uint8_t j=0u;j<3u;++j){
            cs=calibration_store_photocell_center_status(id,(uint8_t)(j+1u),&r->photocell_center[j]);
            ts=calibration_store_photocell_tolerance_status(id,(uint8_t)(j+1u),&r->photocell_tolerance[j]);
            if(cs==CAL_CENTER_BAD_ARGUMENT||ts==CAL_TOLERANCE_BAD_ARGUMENT||
               cs==CAL_CENTER_INVALID||ts==CAL_TOLERANCE_INVALID)return CAL_CANDIDATE_INVALID;
            if((cs==CAL_CENTER_VALID)!=(ts==CAL_TOLERANCE_VALID))return CAL_CANDIDATE_INCOMPLETE;
            r->photocell_calibrated[j]=(cs==CAL_CENTER_VALID);
        }
    }
    uint32_t after;
    if(calibration_store_selected_shift()!=next.shift||
       !calibration_store_bank_epoch(&after)||after!=next.bank_epoch)
        return CAL_CANDIDATE_CONTEXT_UNAVAILABLE;
    *out=next;return CAL_CANDIDATE_OK;
}
