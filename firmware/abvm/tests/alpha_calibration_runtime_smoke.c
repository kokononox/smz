#if !defined(ABVM_ALPHA_MODE) || ABVM_ALPHA_MODE != 1
#error "This smoke test must be compiled with ABVM_ALPHA_MODE=1"
#endif

#define main alpha_legacy_calibration_tests
#include "light_calibration_runtime_smoke.c"
#undef main

/* Host-only completion of the store API used by the Alpha smoke harness. */
bool calibration_store_recal_required_clear(uint8_t profile_id) {
    return profile_id >= 1u && profile_id <= 9u;
}

static void reset_alpha_records(void) {
    alpha_runtime_mask1=alpha_runtime_mask2=0u;
    alpha_saved_mask1=alpha_saved_mask2=0u;
    memset(alpha_centers1,0,sizeof(alpha_centers1));
    memset(alpha_centers2,0,sizeof(alpha_centers2));
    memset(alpha_tolerances1,0,sizeof(alpha_tolerances1));
    memset(alpha_tolerances2,0,sizeof(alpha_tolerances2));
    memset(alpha_saved_centers1,0,sizeof(alpha_saved_centers1));
    memset(alpha_saved_centers2,0,sizeof(alpha_saved_centers2));
    memset(alpha_saved_tolerances1,0,sizeof(alpha_saved_tolerances1));
    memset(alpha_saved_tolerances2,0,sizeof(alpha_saved_tolerances2));
}

static void install_axes(uint16_t mask1,const uint32_t centers1[9],
                         const uint32_t tolerances1[9],uint16_t mask2,
                         const uint32_t centers2[9],
                         const uint32_t tolerances2[9]) {
    uint32_t c1[9],t1[9],c2[9],t2[9];
    for(unsigned i=0;i<9u;i++) {
        c1[i]=(mask1&(1u<<i))?centers1[i]:10000u+i*2000u;
        c2[i]=(mask2&(1u<<i))?centers2[i]:30000u+i*2000u;
        t1[i]=(mask1&(1u<<i))?tolerances1[i]:50u;
        t2[i]=(mask2&(1u<<i))?tolerances2[i]:50u;
    }
    assert(guard_runtime_set_independent_calibrations_mask(0x1ffu,c1,t1,0x1ffu,c2,t2));
}

static void prepare_primary_recovery(void) {
    uint32_t c1[9]={1100u,1100u},t1[9]={100u,100u};
    uint32_t c2[9]={1050u},t2[9]={100u};
    reset_alpha_records();
    dual_sensor_enabled=true;photocell_enabled=false;
    photocell_live_available=false;guard_running=true;
    guard_paused_state=false;active_profile=1u;
    live_pair_available=true;
    live_pair=(LightSensorSnapshot){
        .primary_valid=true,.secondary_present=true,.secondary_valid=true,
        .primary_lux_tenths=1150u,.secondary_lux_tenths=1050u,
        .primary_age_ms=0u,.secondary_age_ms=0u
    };
    calibration_runtime_init(NULL);
    install_axes(0x0003u,c1,t1,0x0001u,c2,t2);
}

static void prepare_secondary_recovery(void) {
    uint32_t c1[9]={950u},t1[9]={100u};
    uint32_t c2[9]={1200u,1200u},t2[9]={100u,100u};
    reset_alpha_records();
    dual_sensor_enabled=true;photocell_enabled=false;
    photocell_live_available=false;guard_running=true;
    guard_paused_state=false;active_profile=1u;
    live_pair_available=true;
    live_pair=(LightSensorSnapshot){
        .primary_valid=true,.secondary_present=true,.secondary_valid=true,
        .primary_lux_tenths=950u,.secondary_lux_tenths=1250u,
        .primary_age_ms=0u,.secondary_age_ms=0u
    };
    calibration_runtime_init(NULL);
    install_axes(0x0001u,c1,t1,0x0003u,c2,t2);
}

static void run_five_second_capture(uint32_t start) {
    for(uint32_t now=start;now<=start+5000u;now+=250u)
        calibration_runtime_service(now);
}

static void assert_independent(uint8_t id,bool secondary,
                               uint32_t expected_center,
                               uint32_t expected_tolerance) {
    uint32_t center=0u,tolerance=0u;bool calibrated=false;
    assert(guard_runtime_get_profile_independent_calibration(id,secondary,
        &center,&tolerance,&calibrated));
    assert(calibrated&&center==expected_center&&
           tolerance==expected_tolerance);
}

int main(void) {
    /* Physical Alpha calibration stores independent raw-axis centers and
     * noise-derived tolerances, and reloads only that format on restart. */
    reset_alpha_records();
    dual_sensor_enabled=true;photocell_enabled=false;
    pair_saved_mask=pair_tolerance_saved_mask=0u;
    pair_calibrated_mask=0u;
    sample_auto_primary=20u;sample_auto_secondary=20u;
    calibration_runtime_init(NULL);
    assert(calibration_runtime_blue_long(0u));
    assert(calibration_runtime_yellow_short(1u));
    calibration_runtime_service(5001u);
    char event[512];
    assert(calibration_runtime_take_event(event,sizeof(event))&&
           strstr(event,"alpha=independent")!=NULL);
    assert(alpha_saved_mask1==1u&&alpha_saved_mask2==1u);
    assert(alpha_saved_centers1[0]==1200u&&
           alpha_saved_centers2[0]==1300u);
    assert(alpha_saved_tolerances1[0]==20u&&
           alpha_saved_tolerances2[0]==20u);
    assert(pair_saved_mask==0u&&pair_calibrated_mask==0u);

    alpha_runtime_mask1=alpha_runtime_mask2=0u;
    calibration_runtime_init(NULL);
    assert(guard_runtime_independent_calibration_mask(false)==1u&&
           guard_runtime_independent_calibration_mask(true)==1u);
    assert_independent(1u,false,1200u,20u);
    assert_independent(1u,true,1300u,20u);

    /* Excessive sensor noise is rejected without replacing a saved center. */
    sample_auto_primary=400u;sample_auto_secondary=20u;
    assert(calibration_runtime_blue_long(6000u));
    assert(calibration_runtime_yellow_short(6001u));
    calibration_runtime_service(11001u);
    assert(calibration_runtime_take_event(event,sizeof(event))&&
           strstr(event,"ERR|CAL|ALPHA-NOISE")!=NULL);
    assert(alpha_saved_centers1[0]==1200u&&
           alpha_saved_tolerances1[0]==20u);
    sample_auto_primary=20u;

    /* A duplicate center is retained but warns in the same saved event. The
     * per-axis masks identify all affected profiles, not just the new one. */
    uint32_t near1[9]={0},near2[9]={0},nt1[9]={0},nt2[9]={0};
    near1[1]=1200u;near2[1]=1600u;nt1[1]=nt2[1]=20u;
    assert(guard_runtime_set_independent_calibrations_mask(2u,near1,nt1,2u,near2,nt2));
    assert(calibration_runtime_yellow_short(12001u));
    calibration_runtime_service(17001u);
    assert(calibration_runtime_take_event(event,sizeof(event)));
    assert(strstr(event,"separation-warning1=003")!=NULL);
    assert(strstr(event,"separation-warning2=000")!=NULL);

    /* Legacy ellipse rows never satisfy Alpha readiness when the independent
     * extension is absent. */
    alpha_saved_mask1=alpha_saved_mask2=0u;
    alpha_runtime_mask1=alpha_runtime_mask2=0u;
    pair_saved_mask=pair_tolerance_saved_mask=pair_calibrated_mask=1u;
    calibration_runtime_init(NULL);
    assert(guard_runtime_independent_calibration_mask(false)==0u&&
           guard_runtime_independent_calibration_mask(true)==0u);

    /* Missing locations suppress self-recovery: an unknown scene must not
     * rewrite a known location merely because one sensor happens to match. */
    prepare_primary_recovery();
    alpha_runtime_mask1 &= (uint16_t)~(1u<<8);
    run_five_second_capture(1000u);
    assert_independent(1u,false,1100u,100u);
    assert(alpha_saved_mask1==0u);

    /* One ambiguous sensor is corrected only after a stable, fresh five-second
     * capture, while the other sensor uniquely confirms the active profile. */
    prepare_primary_recovery();
    assert(alpha_unique(guard_runtime_independent_axis_matches(false,1150u))==0u);
    assert(alpha_unique(guard_runtime_independent_axis_matches(true,1050u))==1u);
    run_five_second_capture(1000u);
    assert_independent(1u,false,1150u,100u);
    assert_independent(1u,true,1050u,100u);
    assert(alpha_saved_mask1==0u); /* flash writes remain deferred during Guard */
    guard_running=false;
    calibration_runtime_service(6010u);
    assert(alpha_saved_mask1==0x0001u&&alpha_saved_mask2==0u);
    assert(alpha_saved_centers1[0]==1150u&&
           alpha_saved_tolerances1[0]==100u);

    /* Recovery is symmetric: L1 confirms while ambiguous L2 is sampled. */
    prepare_secondary_recovery();
    assert(alpha_unique(guard_runtime_independent_axis_matches(false,950u))==1u);
    assert(alpha_unique(guard_runtime_independent_axis_matches(true,1250u))==0u);
    run_five_second_capture(7000u);
    assert_independent(1u,false,950u,100u);
    assert_independent(1u,true,1250u,100u);
    assert(alpha_saved_mask2==0u);
    guard_running=false;
    calibration_runtime_service(12010u);
    assert(alpha_saved_mask1==0u&&alpha_saved_mask2==0x0001u);
    assert(alpha_saved_centers2[0]==1250u&&
           alpha_saved_tolerances2[0]==100u);

    /* If neither axis uniquely confirms the active profile, neither center
     * moves or saves. A contradictory unique pair is also not a repair case. */
    reset_alpha_records();
    uint32_t c1[9]={1100u,1100u},t1[9]={100u,100u};
    uint32_t c2[9]={1200u,1200u},t2[9]={100u,100u};
    dual_sensor_enabled=true;photocell_enabled=false;
    guard_running=true;guard_paused_state=false;active_profile=1u;
    live_pair_available=true;
    live_pair=(LightSensorSnapshot){
        .primary_valid=true,.secondary_present=true,.secondary_valid=true,
        .primary_lux_tenths=1150u,.secondary_lux_tenths=1250u,
        .primary_age_ms=0u,.secondary_age_ms=0u
    };
    calibration_runtime_init(NULL);
    install_axes(0x0003u,c1,t1,0x0003u,c2,t2);
    run_five_second_capture(13000u);
    assert_independent(1u,false,1100u,100u);
    assert_independent(1u,true,1200u,100u);
    assert(alpha_saved_mask1==0u&&alpha_saved_mask2==0u);
    /* Characterization: with broad neighbor ranges a 4.5-lux drift exceeds
     * the 2-lux raw noise but is still independently classified as profile 1.
     * The CURRENT recovery never starts even after a fresh five-second run.
     * This is a known gap, not a test of the experimental joint lab fix. */
    {
        uint32_t dc1[9]={100u}, dc2[9]={200u}, dt1[9]={20u}, dt2[9]={20u};
        reset_alpha_records();
        dual_sensor_enabled=true;photocell_enabled=false;
        photocell_live_available=false;guard_running=true;
        guard_paused_state=false;active_profile=1u;live_pair_available=true;
        live_pair=(LightSensorSnapshot){.primary_valid=true,.secondary_present=true,
            .secondary_valid=true,.primary_lux_tenths=145u,
            .secondary_lux_tenths=200u,.primary_age_ms=0u,.secondary_age_ms=0u};
        calibration_runtime_init(NULL);
        install_axes(1u,dc1,dt1,1u,dc2,dt2);
        assert(alpha_unique(guard_runtime_independent_axis_matches(false,145u))==1u);
        assert(alpha_unique(guard_runtime_independent_axis_matches(true,200u))==1u);
        run_five_second_capture(20000u);
        assert_independent(1u,false,100u,20u);
        assert(alpha_saved_mask1==0u);
    }
    puts("Alpha calibration: independent five-second recovery and deferred persistence passed");
    return 0;
}