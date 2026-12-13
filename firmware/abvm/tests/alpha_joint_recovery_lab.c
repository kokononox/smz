/* HOST-ONLY research prototype, NOT firmware and NOT an authorization gate.
 * Joint uniqueness and an unchanged axis do not prove scene identity.
 * Existing Guard, interlock, build block and persistent storage are untouched.
 * This explores recovery while the joint classifier still recognizes a scene,
 * rather than extending the one-second unknown/ambiguous interlock. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "alpha_independent_sensor.h"
#include "alpha_joint_probe.h"

typedef struct { AlphaRecovery capture; int axis; } LabRecovery;
static uint64_t difference(uint32_t a,uint32_t b) { return a>b?(uint64_t)a-b:(uint64_t)b-a; }
static void reset(LabRecovery *s) { alpha_recovery_reset(&s->capture); s->axis=-1; }
/* Return 1/2 for a proposed primary/secondary center, otherwise 0.
 * Only the non-drifting axis may anchor, must lie inside its original noise
 * interval and independently identify the active profile. The other axis
 * must exceed its raw noise, stay within the joint limit, and not uniquely
 * identify a conflicting profile. Uncertainty or any failed prerequisite
 * resets the whole window. This is provisional, not a verified identity test. */
static int lab_sample(LabRecovery *s,const AlphaJointProbeProfile p[9],
        AlphaAxisProfile ax[9],AlphaAxisProfile ay[9],uint8_t active,
        uint32_t x,uint32_t y,uint32_t now,bool complete,bool fresh,
        uint32_t *center) {
    if(!complete || !fresh || active<1u || active>9u ||
       alpha_joint_probe(p,x,y)!=active) { reset(s); return 0; }
    unsigned i=active-1u;
    uint16_t xm=alpha_axis_matches(ax,x),ym=alpha_axis_matches(ay,y);
    uint8_t xu=alpha_unique(xm), yu=alpha_unique(ym);
    uint64_t dx=difference(x,p[i].x),dy=difference(y,p[i].y);
    int axis=-1; uint16_t anchor_mask=0; uint32_t value=0,noise=0;
    if(dx>p[i].nx && dy<=p[i].ny && yu==active && (!xu||xu==active)) {
        axis=0;anchor_mask=ym;value=x;noise=p[i].nx;
    } else if(dy>p[i].ny && dx<=p[i].nx && xu==active && (!yu||yu==active)) {
        axis=1;anchor_mask=xm;value=y;noise=p[i].ny;
    }
    if(axis<0) { reset(s); return 0; }
    if(s->axis!=axis) { reset(s);s->axis=axis; }
    uint32_t spread=noise>UINT32_MAX/2u?UINT32_MAX:noise*2u;
    /* The old helper accepts an unresolved damaged-axis mask only. Joint mode
       can recognize the active profile on that axis, so after the stricter
       checks above we pass zero to use only its sample/window/spread logic.
       This is a lab adapter, not evidence that firmware is integrated. */
    bool done=alpha_recovery_sample(&s->capture,now,active,anchor_mask,0u,
                                    value,true,spread,center);
    if(done){s->axis=-1;return axis+1;}
    return 0;
}
static void setup(AlphaJointProbeProfile p[9],AlphaAxisProfile a[9],AlphaAxisProfile b[9]) {
    for(unsigned i=0;i<9;i++) {
        p[i]=(AlphaJointProbeProfile){100u+400u*i,200u+400u*i,20u,20u,true};
        a[i]=(AlphaAxisProfile){.center=p[i].x,.tolerance=20u,.calibrated=true};
        b[i]=(AlphaAxisProfile){.center=p[i].y,.tolerance=20u,.calibrated=true};
    }
    alpha_fit_axis(a);alpha_fit_axis(b);
}
static void steady(LabRecovery *r,AlphaJointProbeProfile p[9],AlphaAxisProfile a[9],AlphaAxisProfile b[9],uint32_t x,uint32_t y,int expected) {
    uint32_t out=0;int result=0;
    for(uint32_t t=1000;t<=6000;t+=250) {
        result=lab_sample(r,p,a,b,1,x,y,t,true,true,&out);
        if(t<6000) assert(result==0);
    }
    assert(result==expected);
    if(expected==1)assert(out==x);
    if(expected==2)assert(out==y);
}
int main(void) {
    AlphaJointProbeProfile p[9];AlphaAxisProfile a[9],b[9];LabRecovery r={0};uint32_t out=0;
    setup(p,a,b);reset(&r);
    /* 4.5 lux drift: joint and independent classifiers still identify scene 1,
       so today's independent recovery never starts although raw noise is 2. */
    assert(alpha_joint_probe(p,145,200)==1);
    assert(alpha_unique(alpha_axis_matches(a,145))==1);
    assert(alpha_unique(alpha_axis_matches(b,200))==1);
    steady(&r,p,a,b,145,200,1);
    steady(&r,p,a,b,100,245,2);
    /* Unknown, stale, incomplete, both axes drifting, or no drift never learn. */
    assert(!lab_sample(&r,p,a,b,1,201,200,7000,true,true,&out));assert(!r.capture.active);
    assert(!lab_sample(&r,p,a,b,1,145,200,7000,true,false,&out));assert(!r.capture.active);
    assert(!lab_sample(&r,p,a,b,1,145,200,7000,false,true,&out));assert(!r.capture.active);
    assert(!lab_sample(&r,p,a,b,1,145,245,7000,true,true,&out));assert(!r.capture.active);
    assert(!lab_sample(&r,p,a,b,1,100,200,7000,true,true,&out));assert(!r.capture.active);
    /* Any interruption destroys previously collected time; no early update. */
    assert(!lab_sample(&r,p,a,b,1,145,200,10000,true,true,&out));
    assert(!lab_sample(&r,p,a,b,1,145,200,10500,true,false,&out));assert(!r.capture.active);
    for(uint32_t t=11000;t<=15500;t+=500) assert(!lab_sample(&r,p,a,b,1,145,200,t,true,true,&out));
    assert(lab_sample(&r,p,a,b,1,145,200,16000,true,true,&out)==1);
    /* An active-profile change and a sample gap reset the window. */
    assert(!lab_sample(&r,p,a,b,1,145,200,20000,true,true,&out));
    assert(!lab_sample(&r,p,a,b,2,145,200,20500,true,true,&out));assert(!r.capture.active);
    assert(!lab_sample(&r,p,a,b,1,145,200,21000,true,true,&out));
    assert(!lab_sample(&r,p,a,b,1,145,200,22001,true,true,&out));assert(!r.capture.active);
    /* Spread over 2x noise is rejected even if all pairs remain recognizable. */
    for(uint32_t t=30000;t<=35000;t+=250) assert(!lab_sample(&r,p,a,b,1,((t/250)%2)?121:180,200,t,true,true,&out));
    assert(!r.capture.active);
    /* A conflicting independent drift axis cannot rewrite calibration. */
    setup(p,a,b);p[1].x=140;p[1].y=800;a[1].center=140;b[1].center=800;alpha_fit_axis(a);alpha_fit_axis(b);
    assert(alpha_joint_probe(p,140,200)==1); assert(alpha_unique(alpha_axis_matches(a,140))==2);
    assert(!lab_sample(&r,p,a,b,1,140,200,40000,true,true,&out));assert(!r.capture.active);
    puts("PASS: host-only joint recovery candidate and reset cases");
}
