#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include "optical_return_window.h"
#define ALL OPTICAL_TRANSIENT_ALL_SENSORS
static OpticalReturnResult obs(OpticalReturnWindow *w,uint32_t now,uint32_t *ts,
                              uint8_t mask,bool scene,bool witnesses,bool blocker) {
    return optical_return_observe(w,1,3,7,now,ts,mask,scene,witnesses,blocker);
}
static void sample(uint32_t *t,uint32_t now) { for (int i=0;i<5;i++) t[i]=now; }
static void init(OpticalReturnWindow *w) { assert(optical_return_init(w,1,3,7,3,200,150,250)); }
int main(void) {
    OpticalReturnWindow w; uint32_t t[5];
    assert(!optical_return_init(NULL,1,3,7,3,200,150,250));
    assert(!optical_return_init(&w,1,3,7,1,200,150,250));
    init(&w); sample(t,1000);
    assert(obs(&w,1000,t,ALL,true,true,false)==OPTICAL_RETURN_WAIT);
    assert(obs(&w,1050,t,ALL,true,true,false)==OPTICAL_RETURN_WAIT && w.count==1);
    for(int i=0;i<4;i++) t[i]=1100;
    assert(obs(&w,1100,t,ALL,true,true,false)==OPTICAL_RETURN_WAIT && w.count==1);
    sample(t,1100); assert(obs(&w,1100,t,ALL,true,true,false)==OPTICAL_RETURN_WAIT);
    sample(t,1200); assert(obs(&w,1200,t,ALL,true,true,false)==OPTICAL_RETURN_STABLE);
    assert(obs(&w,1201,t,ALL,true,true,true)==OPTICAL_RETURN_INVALID && !w.count);
    sample(t,1300); assert(obs(&w,1300,t,ALL,true,false,false)==OPTICAL_RETURN_INVALID);
    assert(obs(&w,1300,t,ALL,false,true,false)==OPTICAL_RETURN_INVALID);
    assert(obs(&w,1300,t,ALL-1,true,true,false)==OPTICAL_RETURN_INVALID);
    assert(obs(&w,1451,t,ALL,true,true,false)==OPTICAL_RETURN_INVALID);
    sample(t,1500); assert(obs(&w,1500,t,ALL,true,true,false)==OPTICAL_RETURN_WAIT);
    sample(t,1800); assert(obs(&w,1800,t,ALL,true,true,false)==OPTICAL_RETURN_WAIT && w.count==1);
    assert(optical_return_observe(&w,2,3,7,1800,t,ALL,true,true,false)==OPTICAL_RETURN_CONTEXT_CHANGED);
    assert(obs(&w,1800,t,ALL,true,true,false)==OPTICAL_RETURN_CONTEXT_CHANGED);
    init(&w); assert(optical_return_observe(&w,1,4,7,1800,t,ALL,true,true,false)==OPTICAL_RETURN_CONTEXT_CHANGED);
    init(&w); assert(optical_return_observe(&w,1,3,8,1800,t,ALL,true,true,false)==OPTICAL_RETURN_CONTEXT_CHANGED);
    init(&w); sample(t,2000); obs(&w,2000,t,ALL,true,true,false);
    t[3]=1999; assert(obs(&w,2001,t,ALL,true,true,false)==OPTICAL_RETURN_INVALID);
    init(&w); sample(t,UINT32_MAX-100u);
    assert(obs(&w,UINT32_MAX-100u,t,ALL,true,true,false)==OPTICAL_RETURN_WAIT);
    sample(t,UINT32_MAX); assert(obs(&w,UINT32_MAX,t,ALL,true,true,false)==OPTICAL_RETURN_WAIT);
    sample(t,99u); assert(obs(&w,99u,t,ALL,true,true,false)==OPTICAL_RETURN_STABLE);
    init(&w); sample(t,5000); t[0]=5001;
    assert(obs(&w,5000,t,ALL,true,true,false)==OPTICAL_RETURN_INVALID);
    init(&w); sample(t,5000); obs(&w,5000,t,ALL,true,true,false);
    assert(obs(&w,4999,t,ALL,true,true,false)==OPTICAL_RETURN_INVALID);
    return 0;
}
