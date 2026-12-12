#ifndef AMS_ALPHA_INDEPENDENT_SENSOR_H
#define AMS_ALPHA_INDEPENDENT_SENSOR_H
/* Experimental pure logic, not yet connected to runtime or flash storage.
 * Values are in tenths of a lux. Split overlapping intervals at the middle of
 * the overlap, clamped if necessary to preserve distinct measured centres. */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#define ALPHA_PROFILE_COUNT 9u
#define ALPHA_RECOVERY_MS 5000u
#define ALPHA_RECOVERY_MAX_GAP_MS 1000u
#define ALPHA_RECOVERY_MIN_SAMPLES 8u
#define ALPHA_RECOVERY_MAX_SAMPLES 32u

typedef struct AlphaAxisProfile {
    uint32_t center, tolerance, low, high;
    bool calibrated;
} AlphaAxisProfile;

/* Equal centres remain ambiguous: never assign their shared region by index. */
static inline void alpha_fit_axis(AlphaAxisProfile p[ALPHA_PROFILE_COUNT]) {
    uint8_t order[ALPHA_PROFILE_COUNT],n=0u;
    for(uint8_t i=0;i<ALPHA_PROFILE_COUNT;i++) {
        if(!p[i].calibrated)continue;
        p[i].low=p[i].center>p[i].tolerance?p[i].center-p[i].tolerance:0u;
        uint64_t h=(uint64_t)p[i].center+p[i].tolerance;
        p[i].high=h>UINT32_MAX?UINT32_MAX:(uint32_t)h;
        uint8_t j=n++;
        while(j&&p[order[j-1u]].center>p[i].center){order[j]=order[j-1u];--j;}
        order[j]=i;
    }
    for(uint8_t i=1;i<n;i++) {
        AlphaAxisProfile *a=&p[order[i-1u]],*b=&p[order[i]];
        if(a->center==b->center||a->high<b->low)continue;
        uint32_t overlap_low=b->low>a->low?b->low:a->low;
        uint32_t overlap_high=a->high<b->high?a->high:b->high;
        if(overlap_low>overlap_high)continue;
        uint32_t boundary=overlap_low+(overlap_high-overlap_low)/2u;
        if(boundary<a->center)boundary=a->center;
        if(boundary>=b->center)boundary=b->center-1u;
        if(a->high>boundary)a->high=boundary;
        if(b->low<=boundary)b->low=boundary+1u;
    }
}
/* Return 0 for no match OR ambiguity. Use mask for distinction. */
static inline uint16_t alpha_axis_matches(const AlphaAxisProfile p[ALPHA_PROFILE_COUNT],uint32_t value) {
    uint16_t mask=0u;
    for(uint8_t i=0;i<ALPHA_PROFILE_COUNT;i++)
        if(p[i].calibrated&&value>=p[i].low&&value<=p[i].high)mask|=(uint16_t)(1u<<i);
    return mask;
}
static inline uint8_t alpha_unique(uint16_t mask) {
    if(!mask||(mask&(uint16_t)(mask-1u)))return 0u;
    for(uint8_t i=0;i<ALPHA_PROFILE_COUNT;i++)if(mask==(uint16_t)(1u<<i))return (uint8_t)(i+1u);
    return 0u;
}
/* A conflicting unique match is not a recovery case. */
static inline uint8_t alpha_decide(uint16_t first,uint16_t second) {
    uint8_t a=alpha_unique(first),b=alpha_unique(second);
    if(a&&b)return a==b?a:0u;
    return a?a:b;
}

typedef struct AlphaRecovery {
    bool active;
    uint8_t profile,count,next;
    uint32_t started_at,last_at;
    uint32_t minimum,maximum; /* full capture, not just the median ring */
    uint32_t values[ALPHA_RECOVERY_MAX_SAMPLES];
} AlphaRecovery;
static inline void alpha_recovery_reset(AlphaRecovery *r){memset(r,0,sizeof(*r));}
/* Each call must be a fresh, synchronized pair. Inputs are preclassified masks.
 * Invalid, stale or contradictory input resets the capture. The caller chooses
 * max_spread using its noise policy. Spread covers every sample in the full
 * capture; the median uses the most recent bounded sample ring. A completed
 * capture returns a median only;
 * caller must validate and persist it transactionally before use. */
static inline bool alpha_recovery_sample(AlphaRecovery *r,uint32_t now,uint8_t profile,
        uint16_t healthy_mask,uint16_t damaged_mask,uint32_t value,
        bool fresh,uint32_t max_spread,uint32_t *new_center) {
    if(!fresh||profile<1u||profile>ALPHA_PROFILE_COUNT||
       alpha_unique(healthy_mask)!=profile||alpha_unique(damaged_mask)!=0u) {
        alpha_recovery_reset(r);return false;
    }
    if(!r->active||r->profile!=profile) {
        alpha_recovery_reset(r);r->active=true;r->profile=profile;
        r->started_at=now;r->last_at=now;r->minimum=value;r->maximum=value;
        r->values[0]=value;r->count=1u;r->next=1u;return false;
    }
    uint32_t gap=now-r->last_at;
    if(gap==0u)return false;
    if(gap>ALPHA_RECOVERY_MAX_GAP_MS){alpha_recovery_reset(r);return false;}
    r->last_at=now;
    if(value<r->minimum)r->minimum=value;
    if(value>r->maximum)r->maximum=value;
    r->values[r->next]=value;
    r->next=(uint8_t)((r->next+1u)%ALPHA_RECOVERY_MAX_SAMPLES);
    if(r->count<ALPHA_RECOVERY_MAX_SAMPLES)++r->count;
    if(now-r->started_at<ALPHA_RECOVERY_MS)return false;
    if(r->count<ALPHA_RECOVERY_MIN_SAMPLES||!new_center){alpha_recovery_reset(r);return false;}
    uint32_t sorted[ALPHA_RECOVERY_MAX_SAMPLES];
    memcpy(sorted,r->values,(size_t)r->count*sizeof(sorted[0]));
    for(uint8_t i=1;i<r->count;i++){uint32_t x=sorted[i];uint8_t j=i;while(j&&sorted[j-1u]>x){sorted[j]=sorted[j-1u];--j;}sorted[j]=x;}
    if(r->maximum-r->minimum>max_spread){alpha_recovery_reset(r);return false;}
    *new_center=sorted[r->count/2u];alpha_recovery_reset(r);return true;
}
#endif
