#include <assert.h>
#include <stdio.h>
#include "shift_mode_runtime.h"

int main(void) {
    ShiftModeRuntime mode;
    shift_mode_runtime_reset(&mode);
    assert(shift_mode_runtime_current(&mode)==SHIFT_GLOBAL);

    /* Open contact is day, and does not become actionable before debounce. */
    assert(!shift_mode_runtime_sample(&mode,false,10u));
    assert(shift_mode_runtime_current(&mode)==SHIFT_GLOBAL);
    assert(!shift_mode_runtime_sample(&mode,false,59u));
    assert(shift_mode_runtime_current(&mode)==SHIFT_GLOBAL);
    assert(shift_mode_runtime_sample(&mode,false,60u));
    assert(shift_mode_runtime_current(&mode)==SHIFT_DAY);
    assert(shift_mode_runtime_matches(&mode,SHIFT_DAY));
    assert(!shift_mode_runtime_matches(&mode,SHIFT_NIGHT));

    /* A pending position change is unknown, then becomes night after 50 ms. */
    assert(!shift_mode_runtime_sample(&mode,true,100u));
    assert(shift_mode_runtime_current(&mode)==SHIFT_GLOBAL);
    assert(!shift_mode_runtime_sample(&mode,true,149u));
    assert(shift_mode_runtime_sample(&mode,true,150u));
    assert(shift_mode_runtime_current(&mode)==SHIFT_NIGHT);
    assert(shift_mode_runtime_matches(&mode,SHIFT_NIGHT));
    assert(!shift_mode_runtime_matches(&mode,SHIFT_DAY));

    /* Contact bounce restarts the debounce interval. */
    assert(!shift_mode_runtime_sample(&mode,false,200u));
    assert(shift_mode_runtime_current(&mode)==SHIFT_GLOBAL);
    assert(!shift_mode_runtime_sample(&mode,true,220u));
    /* Returning to the already-selected position restores the stable value. */
    assert(shift_mode_runtime_current(&mode)==SHIFT_NIGHT);
    assert(!shift_mode_runtime_sample(&mode,false,300u));
    assert(shift_mode_runtime_current(&mode)==SHIFT_GLOBAL);
    assert(!shift_mode_runtime_sample(&mode,false,349u));
    assert(shift_mode_runtime_sample(&mode,false,350u));
    assert(shift_mode_runtime_current(&mode)==SHIFT_DAY);

    /* Debounce elapsed time remains correct across uint32_t wraparound. */
    shift_mode_runtime_reset(&mode);
    assert(!shift_mode_runtime_sample(&mode,false,0xfffffff0u));
    assert(!shift_mode_runtime_sample(&mode,false,0x00000020u));
    assert(shift_mode_runtime_current(&mode)==SHIFT_GLOBAL);
    assert(shift_mode_runtime_sample(&mode,false,0x00000022u));
    assert(shift_mode_runtime_current(&mode)==SHIFT_DAY);

    puts("physical shift mode debounce and comparison passed");
    return 0;
}
