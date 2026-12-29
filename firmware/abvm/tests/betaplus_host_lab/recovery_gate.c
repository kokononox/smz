#include "recovery_gate.h"
#include <string.h>
#define RECOVERY_WINDOW_MS 3000u
#define MAX_SAFE_DELTA 0x7fffffffu
static unsigned count3(uint8_t m) {
    return (m & 1u) + ((m >> 1u) & 1u) + ((m >> 2u) & 1u);
}
static GateResult reset(RecoveryGate *g, GateResult result) {
    g->sampling=false; g->voters=0u; return result;
}
bool recovery_gate_init(RecoveryGate *g, uint32_t gap) {
    if (!g || gap == 0u || gap >= RECOVERY_WINDOW_MS) return false;
    memset(g, 0, sizeof(*g)); g->max_gap=gap; g->initialized=true; return true;
}
bool recovery_gate_set_verified_anchor(RecoveryGate *g, uint8_t id) {
    if (!g || !g->initialized || g->sampling || g->latch || id < 1u || id > 9u)
        return false;
    g->anchor=id; return true;
}
GateResult recovery_gate_observe(RecoveryGate *g, GateObservation o) {
    if (!g || !g->initialized) return GATE_MANUAL;
    if (g->latch) return g->latch;
    if (o.held_input) { g->latch=GATE_MANUAL; return reset(g,g->latch); }
    if (o.conflict) { g->latch=GATE_PRIMARY_CONFLICT; return reset(g,g->latch); }
    if (!o.both_ambiguous || !o.fresh || !o.stable || !g->anchor ||
        (o.anchor_votes & (uint8_t)~7u) || count3(o.anchor_votes)<2u)
        return reset(g,GATE_WAIT);
    if (!g->sampling) {
        g->start=g->last=o.now; g->voters=o.anchor_votes; g->sampling=true;
        return GATE_SAMPLING;
    }
    uint32_t delta=o.now-g->last;
    uint32_t elapsed=o.now-g->start;
    uint8_t common=(uint8_t)(g->voters & o.anchor_votes);
    if (!delta || delta>MAX_SAFE_DELTA || elapsed>MAX_SAFE_DELTA)
        return reset(g,GATE_WAIT);
    if (delta>g->max_gap || count3(common)<2u) {
        g->start=g->last=o.now; g->voters=o.anchor_votes;
        return GATE_SAMPLING;
    }
    g->last=o.now; g->voters=common;
    return elapsed>=RECOVERY_WINDOW_MS ? GATE_ELIGIBLE : GATE_SAMPLING;
}
