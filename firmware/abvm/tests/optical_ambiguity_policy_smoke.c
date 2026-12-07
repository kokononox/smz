#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include "optical_ambiguity_policy.h"
#define ALL OPTICAL_TRANSIENT_ALL_SENSORS
#define STEP(p, scene, valid, outside, time, stable, blocked) \
    optical_ambiguity_observe(p,scene,valid,outside,time,1000u,stable,blocked)
int main(void) {
    OpticalAmbiguityPolicy p = {0};
    assert(STEP(NULL,OPTICAL_SCENE_PREVIOUS,ALL,0,0,true,false)==OPTICAL_POLICY_INVALID);
    for (uint8_t bit=1;bit<=16;bit=(uint8_t)(bit<<1)) {
        optical_ambiguity_reset(&p);
        for (uint32_t t=0;t<3000;t+=500)
            assert(STEP(&p,OPTICAL_SCENE_AMBIGUOUS,ALL,bit,t,false,false)==OPTICAL_POLICY_IGNORE_BRIEF);
        assert(STEP(&p,OPTICAL_SCENE_PREVIOUS,ALL,0,2999,true,false)==OPTICAL_POLICY_PASS);
        assert(!p.paused);
        for (uint32_t t=3000;t<6000;t+=500)
            assert(STEP(&p,OPTICAL_SCENE_AMBIGUOUS,ALL,bit,t,false,false)==OPTICAL_POLICY_IGNORE_BRIEF);
        assert(STEP(&p,OPTICAL_SCENE_AMBIGUOUS,ALL,bit,6000,false,false)==OPTICAL_POLICY_PAUSE_ALARM);
        assert(STEP(&p,OPTICAL_SCENE_AMBIGUOUS,ALL,bit,6500,true,false)==OPTICAL_POLICY_HOLD_ALARM);
        assert(STEP(&p,OPTICAL_SCENE_INVALID,0,0,7000,true,false)==OPTICAL_POLICY_HOLD_ALARM);
        assert(STEP(&p,OPTICAL_SCENE_KNOWN_OTHER,ALL,0,7500,true,false)==OPTICAL_POLICY_HOLD_ALARM);
        assert(STEP(&p,OPTICAL_SCENE_PREVIOUS,ALL,0,8000,false,false)==OPTICAL_POLICY_HOLD_ALARM);
        assert(STEP(&p,OPTICAL_SCENE_PREVIOUS,ALL,0,8500,true,true)==OPTICAL_POLICY_HOLD_ALARM);
        assert(STEP(&p,OPTICAL_SCENE_PREVIOUS,ALL,0,9000,true,false)==OPTICAL_POLICY_RESUME_ORIGINAL);
        assert(!p.paused);
    }
    optical_ambiguity_reset(&p);
    assert(STEP(&p,OPTICAL_SCENE_AMBIGUOUS,ALL,1,0,false,false)==OPTICAL_POLICY_IGNORE_BRIEF);
    assert(STEP(&p,OPTICAL_SCENE_KNOWN_OTHER,ALL,1,500,false,false)==OPTICAL_POLICY_PASS);
    assert(STEP(&p,OPTICAL_SCENE_AMBIGUOUS,ALL,1,1000,false,false)==OPTICAL_POLICY_IGNORE_BRIEF);
    assert(STEP(&p,OPTICAL_SCENE_AMBIGUOUS,ALL,2,1500,false,false)==OPTICAL_POLICY_IGNORE_BRIEF);
    assert(STEP(&p,OPTICAL_SCENE_AMBIGUOUS,ALL,3,2000,false,false)==OPTICAL_POLICY_PAUSE_ALARM);
    optical_ambiguity_reset(&p);
    assert(STEP(&p,OPTICAL_SCENE_AMBIGUOUS,ALL,0,0,false,false)==OPTICAL_POLICY_PAUSE_ALARM);
    optical_ambiguity_reset(&p);
    assert(STEP(&p,OPTICAL_SCENE_AMBIGUOUS,ALL,1,0,false,false)==OPTICAL_POLICY_IGNORE_BRIEF);
    assert(STEP(&p,OPTICAL_SCENE_AMBIGUOUS,ALL-1,1,500,false,false)==OPTICAL_POLICY_INVALID);
    assert(STEP(&p,OPTICAL_SCENE_AMBIGUOUS,ALL,1,1000,false,false)==OPTICAL_POLICY_IGNORE_BRIEF);
    assert(STEP(&p,OPTICAL_SCENE_AMBIGUOUS,ALL,1,2001,false,false)==OPTICAL_POLICY_IGNORE_BRIEF);
    assert(STEP(&p,OPTICAL_SCENE_PREVIOUS,ALL,1,2002,true,false)==OPTICAL_POLICY_INVALID);
    optical_ambiguity_reset(&p);
    uint32_t start=UINT32_MAX-1000u;
    for (uint32_t delta=0;delta<3000;delta+=500)
        assert(STEP(&p,OPTICAL_SCENE_AMBIGUOUS,ALL,16,start+delta,false,false)==OPTICAL_POLICY_IGNORE_BRIEF);
    assert(STEP(&p,OPTICAL_SCENE_AMBIGUOUS,ALL,16,start+3000,false,false)==OPTICAL_POLICY_PAUSE_ALARM);
    return 0;
}
