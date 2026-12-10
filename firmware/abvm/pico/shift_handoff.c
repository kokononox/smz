#include "shift_handoff.h"
static bool valid(ShiftKind k) { return k == SHIFT_DAY || k == SHIFT_NIGHT; }
void shift_handoff_block(ShiftHandoff *h) { if(h) h->phase=HANDOFF_BLOCKED; }
static bool latch(ShiftHandoff *h, ShiftRoundDecision d) {
    if (d.action==SHIFT_ROUND_WAIT_WINDOW) { h->phase=HANDOFF_WAIT_WINDOW; return true; }
    if (d.action==SHIFT_ROUND_SWITCH && valid(d.target) && d.target!=h->origin) {
        h->target=d.target; h->phase=HANDOFF_SWITCH_PENDING; return true;
    }
    shift_handoff_block(h); return false;
}
void shift_handoff_begin(ShiftHandoff *h,ShiftKind origin,ShiftRoundDecision d) {
    if(!h)return;
    h->origin=origin;h->target=SHIFT_GLOBAL;h->phase=HANDOFF_BLOCKED;
    if(!valid(origin))return;
    if(d.action==SHIFT_ROUND_CONTINUE) {h->phase=HANDOFF_IDLE;return;}
    (void)latch(h,d);
}
bool shift_handoff_window(ShiftHandoff *h,ShiftRoundDecision d) {
    return h && h->phase==HANDOFF_WAIT_WINDOW && latch(h,d);
}
bool shift_handoff_switched(ShiftHandoff *h,bool reboot_verified) {
    if(!h||h->phase!=HANDOFF_SWITCH_PENDING)return false;
    if(!reboot_verified){shift_handoff_block(h);return false;}
    h->phase=HANDOFF_WAIT_BRIDGE;return true;
}
bool shift_handoff_bridge(ShiftHandoff *h,bool verified,ShiftKind window,ShiftKind identity) {
    if(!h||h->phase!=HANDOFF_WAIT_BRIDGE)return false;
    if(!verified||window!=h->target||identity!=h->target){shift_handoff_block(h);return false;}
    h->phase=HANDOFF_WAIT_RELEASE;return true;
}
void shift_handoff_button(ShiftHandoff *h,bool pressed,ShiftKind window,ShiftKind physical) {
    if(!h||(h->phase!=HANDOFF_WAIT_RELEASE && h->phase!=HANDOFF_WAIT_PRESS))return;
    if(window!=h->target){shift_handoff_block(h);return;}
    if(physical!=h->target){h->phase=HANDOFF_WAIT_RELEASE;return;}
    if(h->phase==HANDOFF_WAIT_RELEASE && !pressed)h->phase=HANDOFF_WAIT_PRESS;
    else if(h->phase==HANDOFF_WAIT_PRESS && pressed)h->phase=HANDOFF_RECHECK;
}
bool shift_handoff_recheck(ShiftHandoff *h,bool verified,ShiftKind window,
                           ShiftKind identity,ShiftKind physical) {
    if(!h||h->phase!=HANDOFF_RECHECK)return false;
    if(!verified||window!=h->target||identity!=h->target||physical!=h->target){shift_handoff_block(h);return false;}
    h->phase=HANDOFF_INSTALL;return true;
}
bool shift_handoff_installed(ShiftHandoff *h,bool ok,ShiftKind window,
                             ShiftKind identity,ShiftKind physical,ShiftKind bank) {
    if(!h||h->phase!=HANDOFF_INSTALL)return false;
    if(!ok||window!=h->target||identity!=h->target||physical!=h->target||bank!=h->target){shift_handoff_block(h);return false;}
    h->phase=HANDOFF_READY;return true;
}
