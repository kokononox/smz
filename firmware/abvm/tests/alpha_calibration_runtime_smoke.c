#if !defined(ABVM_ALPHA_MODE) || ABVM_ALPHA_MODE != 1
#error "This smoke test must be compiled with ABVM_ALPHA_MODE=1"
#endif

#define main alpha_legacy_calibration_tests
#include "light_calibration_runtime_smoke.c"
#undef main

static void prepare_alpha_recovery(uint8_t unique_primary,
                                   uint8_t unique_secondary,
                                   uint32_t lux1,uint32_t lux2) {
    dual_sensor_enabled=true;
    photocell_enabled=false;
    photocell_live_available=false;
    guard_running=true;
    guard_paused_state=false;
    active_profile=1u;
    unique_primary_result=unique_primary;
    unique_secondary_result=unique_secondary;
    pair_calibrated_mask=1u;
    pair_saved_mask=0u;
    pair_tolerance_saved_mask=0u;
    pair_mean[0]=2000u;
    pair_difference[0]=100;
    pair_mean_tolerance[0]=100u;
    pair_difference_tolerance[0]=50u;
    live_pair_available=true;
    memset(&live_pair,0,sizeof(live_pair));
    live_pair.primary_valid=true;
    live_pair.secondary_present=true;
    live_pair.secondary_valid=true;
    live_pair.primary_lux_tenths=lux1;
    live_pair.secondary_lux_tenths=lux2;
    calibration_runtime_init(NULL);
}

static void assert_axis_centers(uint32_t expected_primary,
                                uint32_t expected_secondary) {
    uint32_t mean,tolerance;
    int32_t difference;
    uint32_t difference_tolerance;
    assert(guard_runtime_get_profile_pair_calibration(1u,&mean,&tolerance,
        &difference,&difference_tolerance));
    assert(((int64_t)mean-difference+1)/2==(int64_t)expected_primary);
    assert(((int64_t)mean+difference+1)/2==(int64_t)expected_secondary);
    assert(tolerance==100u&&difference_tolerance==50u);
}

int main(void) {
    uint32_t saved_mean;
    int32_t saved_difference;

    /* No photocell readings are available. A uniquely recognized secondary
     * axis repairs an ambiguous primary axis in this single service pass. */
    prepare_alpha_recovery(0u,1u,1100u,1050u);
    calibration_runtime_service(1000u);
    assert_axis_centers(1100u,1050u);
    assert(pair_saved_mask==0u); /* flash is not written while Guard is active */
    live_pair.primary_lux_tenths=1150u;
    calibration_runtime_service(1010u);
    assert_axis_centers(1100u,1050u); /* one repair per fault episode */
    guard_running=false;
    calibration_runtime_service(1020u);
    assert(calibration_store_dual_light_get(1u,&saved_mean,&saved_difference));
    assert(saved_mean==2150u&&saved_difference==-50);

    /* Recovery is symmetric: a uniquely recognized primary repairs L2 only. */
    prepare_alpha_recovery(1u,0u,950u,1200u);
    calibration_runtime_service(2000u);
    assert_axis_centers(950u,1200u);
    guard_running=false;
    calibration_runtime_service(2010u);
    assert(calibration_store_dual_light_get(1u,&saved_mean,&saved_difference));
    assert(saved_mean==2150u&&saved_difference==250);

    /* The fallback does not guess when neither axis uniquely identifies the
     * active profile, and it does not use photocells as a tie-breaker. */
    prepare_alpha_recovery(0u,0u,1100u,1200u);
    calibration_runtime_service(3000u);
    assert_axis_centers(950u,1050u);
    puts("Alpha calibration: no-photocell immediate symmetric axis recovery passed");
    return 0;
}