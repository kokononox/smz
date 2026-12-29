#ifndef BETAPLUS_RECOVERY_GATE_H
#define BETAPLUS_RECOVERY_GATE_H
#if !defined(BETAPLUS_HOST_ONLY) || BETAPLUS_HOST_ONLY != 1
#error "Experimental recovery gate is host-only; not for device builds"
#endif
#include <stdbool.h>
#include <stdint.h>
/* A decision probe only: it neither stops outputs nor writes calibration.
 * All five sensor observations, validity, unique scene votes and stability
 * must be evaluated independently by the calling test harness. */
typedef enum { GATE_WAIT, GATE_SAMPLING, GATE_ELIGIBLE,
               GATE_PRIMARY_CONFLICT, GATE_MANUAL } GateResult;
typedef struct {
    uint32_t start, last, max_gap;
    uint8_t anchor, voters;
    bool sampling, initialized;
    GateResult latch;
} RecoveryGate;
typedef struct {
    uint32_t now;
    bool both_ambiguous, conflict, fresh, stable, held_input;
    uint8_t anchor_votes; /* bits 0..2: validated votes for frozen anchor */
} GateObservation;
/* max_gap is an explicit test parameter; not an approved production bound. */
bool recovery_gate_init(RecoveryGate *g, uint32_t max_gap);
bool recovery_gate_set_verified_anchor(RecoveryGate *g, uint8_t profile);
GateResult recovery_gate_observe(RecoveryGate *g, GateObservation o);
#endif
