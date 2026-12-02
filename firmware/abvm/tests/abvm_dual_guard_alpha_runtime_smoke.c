#if !defined(ABVM_ALPHA_MODE) || ABVM_ALPHA_MODE != 1
#error "This smoke test must be compiled with ABVM_ALPHA_MODE=1"
#endif

#define main alpha_legacy_photocell_tests
#include "abvm_dual_guard_photocell_runtime_smoke.c"
#undef main

int main(int argc,char **argv) {
    if(argc!=2)return 2;
    FILE *file=fopen(argv[1],"rb");
    if(!file)return 2;
    fseek(file,0,SEEK_END);
    long length=ftell(file);
    rewind(file);
    uint8_t *image=malloc((size_t)length);
    if(!image||fread(image,1,(size_t)length,file)!=(size_t)length)return 2;
    fclose(file);

    pair_snapshot=(LightSensorSnapshot){
        .primary_valid=true,.secondary_present=true,.secondary_valid=true,
        .primary_lux_tenths=957u,.primary_age_ms=0u,
        .secondary_lux_tenths=1043u,.secondary_age_ms=0u
    };
    AbvmVm vm;
    if(!require(abvm_init(&vm,image,(size_t)length),"ABP image")||
       !require(guard_runtime_init(&vm),"v8 descriptor")||
       !require(!guard_runtime_photocell_enabled(),
                "Alpha disables photocell support"))
        return 1;
    if(!require(make_pair_profiles_ambiguous(),
                "overlapping BH1750 candidates are stored")||
       !require(guard_runtime_start(0u),"runtime starts with fresh pair"))
        return 1;

    /* This photocell pair would select P1 in the regular v8 runtime. Alpha
     * must ignore it and leave an unresolved dual-BH1750 overlap unknown. */
    guard_runtime_observe_pair_with_photocells(
        &vm,957u,1043u,true,1100u,true,2100u,10u);
    GuardRuntimeEvent event;
    if(!require(!guard_runtime_take_event(&event)&&
                guard_runtime_active_profile()==0u,
                "photocells cannot arbitrate in Alpha"))
        return 1;

    free(image);
    puts("Alpha Guard: photocells disabled and candidate arbitration skipped");
    return 0;
}