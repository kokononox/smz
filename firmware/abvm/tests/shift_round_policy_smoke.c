#include <assert.h>
#include <stdio.h>
#include "shift_round_policy.h"
#define D(s,n,o) shift_round_decide(true,true,o,s,n,810,1410,210,810)
static void check(ShiftRoundDecision d, ShiftRoundAction a, ShiftKind t) {
 assert(d.action==a); assert(d.target==t);
}
int main(void) {
 check(D(1409,0,SHIFT_DAY),SHIFT_ROUND_CONTINUE,SHIFT_GLOBAL);
 check(D(1409,1,SHIFT_DAY),SHIFT_ROUND_WAIT_WINDOW,SHIFT_GLOBAL);
 check(D(1409,240,SHIFT_DAY),SHIFT_ROUND_WAIT_WINDOW,SHIFT_GLOBAL);
 check(D(1409,241,SHIFT_DAY),SHIFT_ROUND_SWITCH,SHIFT_NIGHT);
 check(D(209,1,SHIFT_DAY),SHIFT_ROUND_UNKNOWN,SHIFT_GLOBAL);
 check(D(809,1,SHIFT_NIGHT),SHIFT_ROUND_SWITCH,SHIFT_DAY);
 check(D(810,1440,SHIFT_DAY),SHIFT_ROUND_REVALIDATE,SHIFT_GLOBAL);
 check(D(810,2880,SHIFT_DAY),SHIFT_ROUND_REVALIDATE,SHIFT_GLOBAL);
 check(D(810,2040,SHIFT_DAY),SHIFT_ROUND_WAIT_WINDOW,SHIFT_GLOBAL);
 check(D(810,UINT32_MAX,SHIFT_DAY),SHIFT_ROUND_REVALIDATE,SHIFT_GLOBAL);
 check(shift_round_decide(true,false,SHIFT_DAY,810,0,810,1410,210,810),SHIFT_ROUND_UNKNOWN,SHIFT_GLOBAL);
 check(shift_round_decide(false,true,SHIFT_DAY,810,0,810,1410,210,810),SHIFT_ROUND_UNKNOWN,SHIFT_GLOBAL);
 check(shift_round_decide(true,true,SHIFT_GLOBAL,810,0,810,1410,210,810),SHIFT_ROUND_UNKNOWN,SHIFT_GLOBAL);
 check(shift_round_decide(true,true,SHIFT_DAY,810,0,810,1410,800,900),SHIFT_ROUND_UNKNOWN,SHIFT_GLOBAL);
 /* Overnight window wraps midnight; both end and following start are exclusive
  * and inclusive respectively, as in the production schedule primitive. */
 check(shift_round_decide(true,true,SHIFT_NIGHT,1439,1,480,1080,1200,360),SHIFT_ROUND_CONTINUE,SHIFT_GLOBAL);
 check(shift_round_decide(true,true,SHIFT_NIGHT,1439,361,480,1080,1200,360),SHIFT_ROUND_WAIT_WINDOW,SHIFT_GLOBAL);
 check(shift_round_decide(true,true,SHIFT_NIGHT,1439,481,480,1080,1200,360),SHIFT_ROUND_SWITCH,SHIFT_DAY);
 /* Every origin minute and sampled boundaries within the following day; compare
  * the optimized implementation against a straightforward reference walk. */
 for(unsigned start=0;start<1440;++start) {
  ShiftKind origin=shift_kind_at_minute(start,810,1410,210,810);
  if(origin==SHIFT_GLOBAL)continue;
  bool left=false;
  for(unsigned n=0;n<=1440;++n) {
   ShiftKind current=shift_kind_at_minute((start+n)%1440,810,1410,210,810);
   if(current!=origin)left=true;
   ShiftRoundAction want=!left?SHIFT_ROUND_CONTINUE:current==SHIFT_GLOBAL?
     SHIFT_ROUND_WAIT_WINDOW:current!=origin?SHIFT_ROUND_SWITCH:SHIFT_ROUND_REVALIDATE;
   if(n % 31u == 0u || n == 1440u)
    check(D(start,n,origin),want,want==SHIFT_ROUND_SWITCH?current:SHIFT_GLOBAL);
  }
 }
 puts("shift round decision model passed");
}
