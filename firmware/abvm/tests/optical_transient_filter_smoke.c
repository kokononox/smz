#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include "optical_transient_filter.h"
#define ALL OPTICAL_TRANSIENT_ALL_SENSORS
static OpticalTransientResult sample(OpticalTransientFilter *s, uint8_t out, uint32_t ms) {
    return optical_transient_observe(s, ALL, out, ms, 1000u);
}
int main(void) {
    OpticalTransientFilter s = {0};
    assert(sample(&s, 1u, 0u)==OPTICAL_TRANSIENT_PENDING);
    for (uint32_t ms=500u;ms<=2500u;ms+=500u)
        assert(sample(&s,1u,ms)==OPTICAL_TRANSIENT_PENDING);
    assert(sample(&s,0u,2999u)==OPTICAL_TRANSIENT_NORMAL);
    assert(sample(&s,1u,3000u)==OPTICAL_TRANSIENT_PENDING);
    for (uint32_t ms=3500u;ms<=5500u;ms+=500u)
        assert(sample(&s,1u,ms)==OPTICAL_TRANSIENT_PENDING);
    assert(sample(&s,1u,5999u)==OPTICAL_TRANSIENT_PENDING);
    assert(sample(&s,1u,6000u)==OPTICAL_TRANSIENT_PERSISTENT);
    assert(sample(&s,1u,6000u)==OPTICAL_TRANSIENT_PERSISTENT);
    assert(sample(&s,2u,6001u)==OPTICAL_TRANSIENT_PENDING);
    assert(sample(&s,3u,6002u)==OPTICAL_TRANSIENT_MULTIPLE);
    assert(sample(&s,4u,6003u)==OPTICAL_TRANSIENT_PENDING);
    assert(optical_transient_observe(&s,0x0fu,4u,6100u,1000u)==OPTICAL_TRANSIENT_INVALID);
    assert(sample(&s,4u,6200u)==OPTICAL_TRANSIENT_PENDING);
    assert(sample(&s,4u,7201u)==OPTICAL_TRANSIENT_PENDING); /* missing interval */
    assert(optical_transient_observe(&s,ALL,0x20u,7202u,1000u)==OPTICAL_TRANSIENT_INVALID);
    assert(optical_transient_observe(&s,ALL,1u,7202u,0u)==OPTICAL_TRANSIENT_INVALID);
    assert(optical_transient_observe(NULL,ALL,1u,7202u,1000u)==OPTICAL_TRANSIENT_INVALID);
    for (uint8_t bit=1u;bit<=16u;bit=(uint8_t)(bit<<1u)) {
        optical_transient_reset(&s);
        for (uint32_t ms=0u;ms<3000u;ms+=500u)
            assert(sample(&s,bit,ms)==OPTICAL_TRANSIENT_PENDING);
        assert(sample(&s,bit,3000u)==OPTICAL_TRANSIENT_PERSISTENT);
    }
    optical_transient_reset(&s);
    uint32_t start=UINT32_MAX-1000u;
    assert(sample(&s,16u,start)==OPTICAL_TRANSIENT_PENDING);
    for (uint32_t elapsed=500u;elapsed<3000u;elapsed+=500u)
        assert(sample(&s,16u,start+elapsed)==OPTICAL_TRANSIENT_PENDING);
    assert(sample(&s,16u,start+3000u)==OPTICAL_TRANSIENT_PERSISTENT);
    return 0;
}
