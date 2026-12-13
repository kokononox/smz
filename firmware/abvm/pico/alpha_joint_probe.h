#ifndef AMS_ALPHA_JOINT_PROBE_H
#define AMS_ALPHA_JOINT_PROBE_H
#include <stdbool.h>
#include <stdint.h>
#define ALPHA_JOINT_COUNT 9
#define ALPHA_JOINT_MAX_TENTHS 100u
/* Experimental: inputs are tenths of a lux. Diagnostic only; it must not authorize actions.
   Unknowns remain unknown: a unique geometric candidate is not proof of identity. */
typedef struct { uint32_t x,y,nx,ny; bool calibrated; } AlphaJointProbeProfile;
static uint64_t alpha_joint_dist_u32(uint32_t a,uint32_t b) {return a>b?(uint64_t)a-b:(uint64_t)b-a;}
static uint64_t alpha_joint_max64(uint64_t a,uint64_t b){return a>b?a:b;}
static uint64_t alpha_joint_min_dist(uint64_t d,uint32_t n){return d>n?d-n:0;}
/* A winner must be within 10 of BOTH current centers and its worst-case
   L-infinity distance must be strictly less than every other plausible
   candidate's best-case distance. Noise is a conservative error bound assumed
   for this experiment, not a validated statistical or hardware guarantee. */
static uint8_t alpha_joint_probe(const AlphaJointProbeProfile p[ALPHA_JOINT_COUNT],uint32_t x,uint32_t y){
 uint64_t dx[ALPHA_JOINT_COUNT],dy[ALPHA_JOINT_COUNT],lo[ALPHA_JOINT_COUNT],hi[ALPHA_JOINT_COUNT];
 for(int i=0;i<ALPHA_JOINT_COUNT;i++){
  dx[i]=alpha_joint_dist_u32(x,p[i].x);dy[i]=alpha_joint_dist_u32(y,p[i].y);
  lo[i]=alpha_joint_max64(alpha_joint_min_dist(dx[i],p[i].nx),alpha_joint_min_dist(dy[i],p[i].ny));
  hi[i]=alpha_joint_max64(dx[i]+p[i].nx,dy[i]+p[i].ny);
 }
 uint8_t winner=0;
 for(int i=0;i<ALPHA_JOINT_COUNT;i++){
  if(!p[i].calibrated||dx[i]>ALPHA_JOINT_MAX_TENTHS||dy[i]>ALPHA_JOINT_MAX_TENTHS)continue;
  bool dominates=true;
  for(int j=0;j<ALPHA_JOINT_COUNT;j++){
   if(i==j||!p[j].calibrated||lo[j]>ALPHA_JOINT_MAX_TENTHS)continue;
   if(hi[i]>=lo[j]){dominates=false;break;}
  }
  if(dominates){if(winner)return 0;winner=(uint8_t)(i+1);}
 }
 return winner;
}
#endif
