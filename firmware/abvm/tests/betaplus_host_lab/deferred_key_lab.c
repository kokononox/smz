#include "deferred_key_lab.h"

static bool same_lane(const AbvmLane *lane, uint32_t pc) {
    return lane->active && lane->blocked == ABVM_BLOCK_ACTION &&
           lane->reserved == 1u && lane->pc == pc;
}
bool defer_key_capture(DeferredKeyLab *q, const AbvmVm *vm, const AbvmEvent *e) {
    if (!q || !vm || !e || q->occupied || vm->status != ABVM_STATUS_RUNNING ||
        e->type != ABVM_EVENT_ACTION || e->opcode != ABVM_OP_KEY ||
        e->lane >= ABVM_MAX_LANES || e->route_id != vm->route_id ||
        !same_lane(&vm->lanes[e->lane], vm->lanes[e->lane].pc)) return false;
    q->event = *e;
    q->event.message = 0; /* Never retain a borrowed message pointer. */
    q->pc = vm->lanes[e->lane].pc;
    q->generation = vm->route_generation;
    q->occupied = true;
    return true;
}
DeferredResult defer_key_poll(DeferredKeyLab *q, const AbvmVm *vm,
                              bool usb_ready, bool keyboard_locked, bool release_confirmed) {
    if (!q || !q->occupied) return DEFER_EMPTY;
    if (!vm || vm->route_generation != q->generation ||
        (vm->status != ABVM_STATUS_RUNNING && vm->status != ABVM_STATUS_PAUSED))
        goto stale;
    if (vm->route_id != q->event.route_id) {
        /* A real suspended VM context owns the action; wait for its restoration. */
        if (!vm->suspended.valid || vm->suspended.route_id != q->event.route_id ||
            !same_lane(&vm->suspended.lanes[q->event.lane], q->pc)) goto stale;
        return DEFER_WAIT;
    }
    if (!same_lane(&vm->lanes[q->event.lane], q->pc)) goto stale;
    if (vm->status == ABVM_STATUS_PAUSED || vm->pending_release ||
        !usb_ready || keyboard_locked || !release_confirmed) return DEFER_WAIT;
    return DEFER_READY;
stale:
    q->occupied = false;
    return DEFER_STALE;
}
void defer_key_accepted(DeferredKeyLab *q) { if (q) q->occupied = false; }
