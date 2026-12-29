#include "recovery_gate.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static GateObservation sample(uint32_t t, uint8_t votes) {
    GateObservation o={.now=t,.both_ambiguous=true,.fresh=true,.stable=true,
                       .anchor_votes=votes}; return o;
}
static void setup(RecoveryGate *g) {
    assert(recovery_gate_init(g,250)); assert(recovery_gate_set_verified_anchor(g,4));
}
static void full_window(RecoveryGate *g, uint32_t base, uint8_t votes) {
    for (uint32_t i=0; i<=30; ++i) {
        GateResult r=recovery_gate_observe(g,sample(base+i*100u,votes));
        assert(r==(i==30?GATE_ELIGIBLE:GATE_SAMPLING));
    }
}
int main(void) {
    RecoveryGate g; GateObservation o;
    assert(!recovery_gate_init(NULL,250)); assert(!recovery_gate_init(&g,0));
    assert(!recovery_gate_init(&g,3000)); assert(!recovery_gate_init(&g,3001)); assert(recovery_gate_init(&g,250));
    assert(!recovery_gate_set_verified_anchor(&g,0));
    assert(!recovery_gate_set_verified_anchor(&g,10));
    assert(recovery_gate_observe(&g,sample(0,3))==GATE_WAIT);
    assert(recovery_gate_set_verified_anchor(&g,4));
    full_window(&g,0,3);
    assert(!recovery_gate_set_verified_anchor(&g,5));
    o=sample(3100,3); o.stable=false;
    assert(recovery_gate_observe(&g,o)==GATE_WAIT);
    assert(recovery_gate_set_verified_anchor(&g,5));
    setup(&g); full_window(&g,UINT32_MAX-1500u,7); /* timer wrap */
    setup(&g); assert(recovery_gate_observe(&g,sample(0,3))==GATE_SAMPLING);
    assert(recovery_gate_observe(&g,sample(100,6))==GATE_SAMPLING);
    assert(g.start==100 && g.voters==6); /* changing quorum restarts */
    assert(recovery_gate_observe(&g,sample(100,6))==GATE_WAIT); /* duplicate */
    setup(&g); recovery_gate_observe(&g,sample(1000,3));
    assert(recovery_gate_observe(&g,sample(900,3))==GATE_WAIT); /* backwards */
    setup(&g); recovery_gate_observe(&g,sample(0,3));
    assert(recovery_gate_observe(&g,sample(251,3))==GATE_SAMPLING);
    assert(g.start==251);
    o=sample(350,3); o.fresh=false; assert(recovery_gate_observe(&g,o)==GATE_WAIT);
    o=sample(400,1); assert(recovery_gate_observe(&g,o)==GATE_WAIT);
    o=sample(500,0x83); assert(recovery_gate_observe(&g,o)==GATE_WAIT);
    o=sample(600,3); o.both_ambiguous=false;
    assert(recovery_gate_observe(&g,o)==GATE_WAIT);
    o=sample(700,3); o.conflict=true;
    assert(recovery_gate_observe(&g,o)==GATE_PRIMARY_CONFLICT);
    assert(recovery_gate_observe(&g,sample(800,3))==GATE_PRIMARY_CONFLICT);
    assert(!recovery_gate_set_verified_anchor(&g,1));
    setup(&g); o=sample(0,3); o.held_input=true;
    assert(recovery_gate_observe(&g,o)==GATE_MANUAL);
    assert(recovery_gate_observe(&g,sample(100,3))==GATE_MANUAL);
    puts("host-only BetaPlus continuous-vote gate: PASS");
    return 0;
}
