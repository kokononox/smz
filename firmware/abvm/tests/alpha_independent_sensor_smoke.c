#include <assert.h>
#include <stdio.h>
#include "alpha_independent_sensor.h"
#define BIT(i) ((uint16_t)(1u<<(i)))
int main(void) {
    AlphaAxisProfile a[ALPHA_PROFILE_COUNT]={0};
    a[0]=(AlphaAxisProfile){.center=15,.tolerance=5,.calibrated=true};
    a[1]=(AlphaAxisProfile){.center=21,.tolerance=5,.calibrated=true};
    alpha_fit_axis(a);
    assert(a[0].low==13&&a[0].high==17&&a[1].low==19&&a[1].high==23);
    assert(alpha_axis_matches(a,18)==0);assert(alpha_axis_matches(a,19)==BIT(1));
    assert(a[0].center==15&&a[0].tolerance==5);
    a[1].center=15;alpha_fit_axis(a);assert(alpha_unique(alpha_axis_matches(a,15))==0);
    assert(alpha_decide(BIT(0),BIT(0))==1);
    assert(alpha_decide(BIT(0),0)==1);
    assert(alpha_decide(BIT(0),BIT(0)|BIT(1))==1);
    assert(alpha_decide(BIT(0),BIT(1))==0);
    assert(alpha_decide(BIT(0)|BIT(1),BIT(0)|BIT(1))==0);
    /* User scenarios, lux converted to tenths. Position order need not match
     * brightness order and adding a profile refits existing ranges. */
    AlphaAxisProfile x[ALPHA_PROFILE_COUNT]={0};
    x[0]=(AlphaAxisProfile){.center=250,.tolerance=20,.calibrated=true};
    alpha_fit_axis(x);assert(x[0].low==230&&x[0].high==270);
    x[1]=(AlphaAxisProfile){.center=350,.tolerance=20,.calibrated=true};
    x[2]=(AlphaAxisProfile){.center=150,.tolerance=20,.calibrated=true};
    alpha_fit_axis(x);assert(x[0].low==201&&x[0].high==299);
    assert(alpha_axis_matches(x,200)==0&&alpha_axis_matches(x,201)==BIT(0));
    x[2].center=220;alpha_fit_axis(x);
    assert(x[0].low==236&&x[0].high==299);
    assert((alpha_axis_constrained_mask(x)&BIT(0))!=0);
    /* Independent second axis, shuffled in original scene order. */
    AlphaAxisProfile y[ALPHA_PROFILE_COUNT]={0};
    uint32_t vals[8]={10,760,560,410,330,970,310,1110};
    for(unsigned i=0;i<8;i++)y[i]=(AlphaAxisProfile){
        .center=vals[i],.tolerance=20,.calibrated=true};
    alpha_fit_axis(y);assert(y[6].low==161&&y[6].high==319);
    /* Equal centres must have identical ranges and stay ambiguous throughout
     * their entire shared range, including unequal raw tolerances. */
    AlphaAxisProfile d[ALPHA_PROFILE_COUNT]={0};
    d[0]=(AlphaAxisProfile){.center=100,.tolerance=20,.calibrated=true};
    d[1]=(AlphaAxisProfile){.center=100,.tolerance=60,.calibrated=true};
    alpha_fit_axis(d);assert(d[0].low==40&&d[1].low==40);
    assert(d[0].high==160&&d[1].high==160);
    assert(alpha_axis_matches(d,50)==(BIT(0)|BIT(1)));
    assert(alpha_axis_constrained_mask(d)==(BIT(0)|BIT(1)));
    d[2]=(AlphaAxisProfile){.center=101,.tolerance=20,.calibrated=true};
    alpha_fit_axis(d);assert(alpha_axis_matches(d,100)==(BIT(0)|BIT(1)));
    assert(alpha_axis_matches(d,101)==BIT(2));
    /* Saturation and nonnegative lower bounds. */
    AlphaAxisProfile z[ALPHA_PROFILE_COUNT]={0};
    z[0]=(AlphaAxisProfile){.center=0,.tolerance=20,.calibrated=true};
    z[1]=(AlphaAxisProfile){.center=UINT32_MAX,.tolerance=20,.calibrated=true};
    alpha_fit_axis(z);assert(z[0].low==0&&z[1].high==UINT32_MAX);
    /* Deterministic randomized checks: every measured center is preserved,
     * unequal centers never overlap, equal centers remain ambiguous. */
    uint32_t seed=0x43f21u;
    for(unsigned trial=0;trial<10000u;trial++) {
        AlphaAxisProfile q[ALPHA_PROFILE_COUNT]={0};
        for(unsigned i=0;i<ALPHA_PROFILE_COUNT;i++) {
            seed=seed*1664525u+1013904223u;
            q[i]=(AlphaAxisProfile){.center=(seed>>12)%80u,
                .tolerance=1u+((seed>>20)%30u),.calibrated=(seed&3u)!=0u};
        }
        alpha_fit_axis(q);
        for(unsigned i=0;i<ALPHA_PROFILE_COUNT;i++) {
            if(!q[i].calibrated)continue;
            uint16_t equals=0u;
            for(unsigned j=0;j<ALPHA_PROFILE_COUNT;j++) {
                if(!q[j].calibrated)continue;
                if(q[j].center==q[i].center)equals|=BIT(j);
                else assert(q[i].high<q[j].low||q[j].high<q[i].low);
            }
            assert(q[i].low<=q[i].center&&q[i].center<=q[i].high);
            assert(alpha_axis_matches(q,q[i].center)==equals);
        }
    }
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
