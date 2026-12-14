#ifndef AMS_ALPHA_INDEPENDENT_SENSOR_H
#define AMS_ALPHA_INDEPENDENT_SENSOR_H
/* Pure Alpha classifier/recovery helpers used by Guard and calibration.
 * Values are in tenths of a lux. Each side extends toward the midpoint of
 * neighboring measured centers; equal centers remain ambiguous. */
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

/* Center spacing sets asymmetric recognition bounds; raw noise tolerance is
 * retained for quality checks and recovery. Equal centers share identical
 * bounds even with different measured noise, so neither wins by index.
 * For a solitary distinct center, use the largest raw tolerance in its group.
 * Midpoints are left unassigned where resolution permits, while preserving
 * every distinct center even for adjacent quantized readings. */
static inline void alpha_fit_axis(AlphaAxisProfile p[ALPHA_PROFILE_COUNT]) {
    for(uint8_t i=0u;i<ALPHA_PROFILE_COUNT;i++) {
        if(!p[i].calibrated)continue;
        uint32_t center=p[i].center, below=0u, above=UINT32_MAX;
        uint32_t group_tolerance=p[i].tolerance;
        bool has_below=false,has_above=false;
        for(uint8_t j=0u;j<ALPHA_PROFILE_COUNT;j++) {
            if(!p[j].calibrated)continue;
            uint32_t other=p[j].center;
            if(other==center && p[j].tolerance>group_tolerance)
                group_tolerance=p[j].tolerance;
            if(other<center && (!has_below || other>below))
                { below=other;has_below=true; }
            if(other>center && (!has_above || other<above))
                { above=other;has_above=true; }
        }
        if(!has_below && !has_above) {
            p[i].low=center>group_tolerance?center-group_tolerance:0u;
            uint64_t high=(uint64_t)center+group_tolerance;
            p[i].high=high>UINT32_MAX?UINT32_MAX:(uint32_t)high;
            continue;
        }
        if(has_below) {
            uint32_t midpoint=below+(center-below)/2u;
            p[i].low=midpoint<center?midpoint+1u:center;
        } else {
            uint32_t half=(above-center)/2u;
            uint32_t radius=half?half-1u:0u;
            p[i].low=center>radius?center-radius:0u;
        }
        if(has_above) {
            uint32_t midpoint=center+(above-center)/2u;
            p[i].high=midpoint>center?midpoint-1u:center;
        } else {
            uint32_t half=(center-below)/2u;
            uint32_t radius=half?half-1u:0u;
            uint64_t high=(uint64_t)center+radius;
            p[i].high=high>UINT32_MAX?UINT32_MAX:(uint32_t)high;
        }
    }
}
/* Warn when a fitted side is narrower than the observed/floor noise, or
 * when equal centers make unique classification impossible. Zero lux is a
 * physical lower limit, not a calibration-separation failure. */
static inline uint16_t alpha_axis_constrained_mask(const AlphaAxisProfile p[ALPHA_PROFILE_COUNT]) {
    uint16_t mask=0u;
    for(uint8_t i=0u;i<ALPHA_PROFILE_COUNT;i++) {
        if(!p[i].calibrated)continue;
        bool constrained=(p[i].low>0u && p[i].center-p[i].low<p[i].tolerance)||
                         (p[i].high-p[i].center<p[i].tolerance);
        for(uint8_t j=0u;j<ALPHA_PROFILE_COUNT;j++)
            if(i!=j && p[j].calibrated && p[j].center==p[i].center)
                constrained=true;
        if(constrained)mask|=(uint16_t)(1u<<i);
    }
    return mask;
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
 * capture returns a median only; the caller must validate it and choose an
 * appropriate persistence/activation transaction before applying it. */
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
