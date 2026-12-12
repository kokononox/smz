#include <assert.h>
#include <stdio.h>
#include "alpha_independent_sensor.h"
#define BIT(i) ((uint16_t)(1u<<(i)))
int main(void) {
    AlphaAxisProfile a[ALPHA_PROFILE_COUNT]={0};
    a[0]=(AlphaAxisProfile){.center=15,.tolerance=5,.calibrated=true};
    a[1]=(AlphaAxisProfile){.center=21,.tolerance=5,.calibrated=true};
    alpha_fit_axis(a);
    assert(a[0].low==10&&a[0].high==18&&a[1].low==19&&a[1].high==26);
    assert(alpha_axis_matches(a,18)==BIT(0));assert(alpha_axis_matches(a,19)==BIT(1));
    assert(a[0].center==15&&a[0].tolerance==5);
    a[1].center=15;alpha_fit_axis(a);assert(alpha_unique(alpha_axis_matches(a,15))==0);
    assert(alpha_decide(BIT(0),BIT(0))==1);
    assert(alpha_decide(BIT(0),0)==1);
    assert(alpha_decide(BIT(0),BIT(0)|BIT(1))==1);
    assert(alpha_decide(BIT(0),BIT(1))==0);
    assert(alpha_decide(BIT(0)|BIT(1),BIT(0)|BIT(1))==0);
    AlphaRecovery r={0};uint32_t center=0;
    for(uint32_t t=0;t<5000;t+=500)assert(!alpha_recovery_sample(&r,t,1,BIT(0),0,100+t/1000,true,10,&center));
    assert(alpha_recovery_sample(&r,5000,1,BIT(0),0,104,true,10,&center));
    assert(center>=100&&center<=105&&!r.active);
    assert(!alpha_recovery_sample(&r,6000,1,BIT(0),0,100,true,10,&center));
    assert(!alpha_recovery_sample(&r,6500,1,BIT(0),BIT(1),100,true,10,&center)&&!r.active);
    assert(!alpha_recovery_sample(&r,7000,1,BIT(0),0,100,true,10,&center));
    assert(!alpha_recovery_sample(&r,8500,1,BIT(0),0,100,true,10,&center)&&!r.active);
    for(uint32_t t=0;t<=5000;t+=500)
       assert(!alpha_recovery_sample(&r,10000+t,1,BIT(0),0,t==2500?150:100,true,10,&center));
    assert(!r.active);
    /* Samples evicted from the median ring still belong to the 5 s window.
     * A brief early outlier must not be forgotten at faster sampling rates. */
    for(uint32_t t=0;t<=5000;t+=100) {
        bool done=alpha_recovery_sample(&r,20000+t,1,BIT(0),0,
                                        t==100?150u:100u,true,10,&center);
        assert(!done);
    }
    assert(!r.active);
    puts("independent axis prototype: passed");return 0;
}
