#define main prior_guard_main
#include "alpha_joint_guard_active_smoke.c"
#undef main

static void init(AbvmVm *vm) {
 make_descriptor();memset(vm,0,sizeof(*vm));assert(guard_runtime_init(vm));
 uint32_t x[9]={100u,500u,900u,1300u,1700u,2100u,2500u,2900u,3300u};
 uint32_t y[9]={200u,600u,1000u,1400u,1800u,2200u,2600u,3000u,3400u};
 uint32_t n[9]={20u,20u,20u,20u,20u,20u,20u,20u,20u};
 assert(guard_runtime_set_independent_calibrations_mask(0x1ffu,x,n,0x1ffu,y,n));
 assert(guard_runtime_start(0u));guard_runtime_observe_pair(vm,100u,200u,0u);guard_runtime_observe_pair(vm,100u,200u,1u);
 assert(guard_runtime_active_profile()==1u);vm->status=ABVM_STATUS_RUNNING;vm->route_id=5u;
 pair_snapshot.primary_age_ms=pair_snapshot.secondary_age_ms=0;
}
static void scene(AbvmVm *vm,uint32_t x,uint32_t y,uint32_t t) {
 pair_snapshot.primary_lux_tenths=x; pair_snapshot.secondary_lux_tenths=y;guard_runtime_service(vm,t);
}
int main(void) {
 AbvmVm vm;
 init(&vm);
 assert(guard_runtime_profile_matches_pair(1u,100u,200u));
 for(unsigned t=100;t<=6100;t+=250)scene(&vm,100u,200u,t);
 assert(vm.status==ABVM_STATUS_RUNNING);puts("same-pair unrelated scene: matched profile 1; continued >5s (identity cannot be inferred)");
 init(&vm);assert(guard_runtime_profile_matches_pair(1u,145u,200u));
 for(unsigned t=100;t<=6100;t+=250)scene(&vm,145u,200u,t);
 assert(vm.status==ABVM_STATUS_RUNNING);puts("unrelated scene at (14.5,20): matched profile 1; continued >5s");
 init(&vm);assert(guard_runtime_profile_matches_pair(1u,200u,200u));
 assert(!guard_runtime_profile_matches_pair(1u,201u,200u));
 scene(&vm,201u,200u,100u);scene(&vm,201u,200u,1099u);assert(vm.status==ABVM_STATUS_RUNNING);
 scene(&vm,201u,200u,1100u);assert(vm.status==ABVM_STATUS_STOPPED);
 puts("+10.0 lux matched; +10.1 lux unassigned and stopped after 1 s");
 init(&vm);assert(guard_runtime_profile_matches_pair(2u,500u,600u));
 for(unsigned t=100;t<=2100;t+=250)scene(&vm,500u,600u,t);
 assert(vm.status==ABVM_STATUS_RUNNING);puts("other calibrated exact pair: recognized as profile 2; no uncertainty stop");
 return 0;
}
