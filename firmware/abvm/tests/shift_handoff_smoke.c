#include <assert.h>
#include <stdio.h>
#include "shift_handoff.h"
static ShiftRoundDecision gap(void){return (ShiftRoundDecision){SHIFT_ROUND_WAIT_WINDOW,SHIFT_GLOBAL};}
static ShiftRoundDecision sw(ShiftKind k){return (ShiftRoundDecision){SHIFT_ROUND_SWITCH,k};}
static ShiftHandoff switched(void){ShiftHandoff h;shift_handoff_begin(&h,SHIFT_DAY,gap());assert(shift_handoff_window(&h,sw(SHIFT_NIGHT)));assert(shift_handoff_switched(&h,true));return h;}
static ShiftHandoff press(void){ShiftHandoff h=switched();assert(shift_handoff_bridge(&h,true,SHIFT_NIGHT,SHIFT_NIGHT));
 shift_handoff_button(&h,true,SHIFT_NIGHT,SHIFT_NIGHT);assert(h.phase==HANDOFF_WAIT_RELEASE);
 shift_handoff_button(&h,false,SHIFT_NIGHT,SHIFT_NIGHT);assert(h.phase==HANDOFF_WAIT_PRESS);
 shift_handoff_button(&h,true,SHIFT_NIGHT,SHIFT_NIGHT);assert(h.phase==HANDOFF_RECHECK);return h;}
int main(void){
 ShiftHandoff h;shift_handoff_begin(&h,SHIFT_DAY,gap());assert(h.phase==HANDOFF_WAIT_WINDOW);
 assert(shift_handoff_window(&h,gap()));assert(h.phase==HANDOFF_WAIT_WINDOW);
 assert(shift_handoff_window(&h,sw(SHIFT_NIGHT)));assert(!shift_handoff_window(&h,sw(SHIFT_NIGHT)));
 assert(!shift_handoff_switched(&h,false));assert(h.phase==HANDOFF_BLOCKED);assert(!shift_handoff_switched(&h,true));
 h=switched();assert(!shift_handoff_bridge(&h,true,SHIFT_NIGHT,SHIFT_DAY));assert(h.phase==HANDOFF_BLOCKED);
 h=switched();assert(shift_handoff_bridge(&h,true,SHIFT_NIGHT,SHIFT_NIGHT));
 shift_handoff_button(&h,false,SHIFT_NIGHT,SHIFT_DAY);assert(h.phase==HANDOFF_WAIT_RELEASE);
 shift_handoff_button(&h,true,SHIFT_NIGHT,SHIFT_NIGHT);assert(h.phase==HANDOFF_WAIT_RELEASE);
 shift_handoff_button(&h,false,SHIFT_NIGHT,SHIFT_NIGHT);shift_handoff_button(&h,true,SHIFT_GLOBAL,SHIFT_NIGHT);assert(h.phase==HANDOFF_BLOCKED);
 h=press();assert(!shift_handoff_recheck(&h,false,SHIFT_NIGHT,SHIFT_NIGHT,SHIFT_NIGHT));assert(h.phase==HANDOFF_BLOCKED);
 h=press();assert(shift_handoff_recheck(&h,true,SHIFT_NIGHT,SHIFT_NIGHT,SHIFT_NIGHT));
 assert(!shift_handoff_installed(&h,true,SHIFT_NIGHT,SHIFT_NIGHT,SHIFT_NIGHT,SHIFT_DAY));assert(h.phase==HANDOFF_BLOCKED);
 h=press();assert(!shift_handoff_recheck(&h,true,SHIFT_NIGHT,SHIFT_NIGHT,SHIFT_DAY));assert(h.phase==HANDOFF_BLOCKED);
 h=press();assert(shift_handoff_recheck(&h,true,SHIFT_NIGHT,SHIFT_NIGHT,SHIFT_NIGHT));
 assert(!shift_handoff_installed(&h,false,SHIFT_NIGHT,SHIFT_NIGHT,SHIFT_NIGHT,SHIFT_NIGHT));assert(h.phase==HANDOFF_BLOCKED);
 h=press();assert(shift_handoff_recheck(&h,true,SHIFT_NIGHT,SHIFT_NIGHT,SHIFT_NIGHT));
 assert(!shift_handoff_installed(&h,true,SHIFT_DAY,SHIFT_NIGHT,SHIFT_NIGHT,SHIFT_NIGHT));assert(h.phase==HANDOFF_BLOCKED);
 h=press();assert(shift_handoff_recheck(&h,true,SHIFT_NIGHT,SHIFT_NIGHT,SHIFT_NIGHT));
 assert(shift_handoff_installed(&h,true,SHIFT_NIGHT,SHIFT_NIGHT,SHIFT_NIGHT,SHIFT_NIGHT));assert(h.phase==HANDOFF_READY);
 shift_handoff_begin(&h,SHIFT_DAY,(ShiftRoundDecision){SHIFT_ROUND_REVALIDATE,SHIFT_GLOBAL});assert(h.phase==HANDOFF_BLOCKED);
 shift_handoff_begin(&h,SHIFT_NIGHT,sw(SHIFT_DAY));assert(shift_handoff_switched(&h,true));assert(shift_handoff_bridge(&h,true,SHIFT_DAY,SHIFT_DAY));
 puts("shift handoff protocol passed");
}
