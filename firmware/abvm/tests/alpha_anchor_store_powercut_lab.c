/* Host-only storage prototype tests. Flash simulation is NOT RP2040 hardware. */
#define main old_powercut_main
#include "alpha_calibration_powercut_smoke.c"
#undef main
static AbvmVm vm;
static void boot(void) { calibration_store_init(&vm); }
static void expect_pair(uint32_t a,uint32_t b) {
    uint32_t x,y,t;
    assert(calibration_store_independent_get(1,false,&x,&t)&&x==a&&t==20);
    assert(calibration_store_independent_get(1,true,&y,&t)&&y==b&&t==25);
    assert(alpha_anchor_store_get(1,false,&x)&&x==a);
    assert(alpha_anchor_store_get(1,true,&y)&&y==b);
}
static void init_blank(void) {
    memset(test_flash,0xff,PICO_FLASH_SIZE_BYTES);
    memset(&vm,0,sizeof(vm));memset(vm.header.program_sha256,0x42,32);
    cut_at=-1;inject_corruption=false;boot();
}
static void migration(void) {
    init_blank();uint32_t x;
    put(100,200);
    /* Convert the active extension to an exact legacy v1 record with valid CRC. */
    AlphaCalibrationExtension *v1=(AlphaCalibrationExtension *)(test_flash+active_offset+ALPHA_EXT_OFFSET);
    v1->version=ALPHA_EXT_VERSION;v1->crc32=independent_crc(v1);
    memset((uint8_t *)v1+sizeof(*v1),0xff,FLASH_PAGE_SIZE-sizeof(*v1));
    boot();uint32_t center,tol;
    assert(calibration_store_independent_get(1,false,&center,&tol)&&center==100);
    assert(!alpha_anchor_store_get(1,false,&x)&&!alpha_anchor_store_get(1,true,&x));
    put(145,245);boot();
    assert(!alpha_anchor_store_get(1,false,&x)&&!alpha_anchor_store_get(1,true,&x));
    assert(alpha_anchor_store_manual(1,110,20,210,25));boot();expect_pair(110,210);
    printf("legacy v1 and subsequent recovery: no anchor inferred; manual transaction: ok\n");
}
static void run_cut(bool reverse) {
    init_blank();assert(alpha_anchor_store_manual(1,100,20,200,25));
    if(reverse)assert(alpha_anchor_store_manual(1,100,20,200,25));
    uint8_t snapshot[2*FLASH_SECTOR_SIZE];
    memcpy(snapshot,test_flash+CAL_OFFSET_A,sizeof(snapshot));
    volatile unsigned old=0,new=0;
    const long total=FLASH_SECTOR_SIZE+3*FLASH_PAGE_SIZE;
    for(long cut=0;cut<=total;cut++) {
        memcpy(test_flash+CAL_OFFSET_A,snapshot,sizeof(snapshot));cut_at=-1;boot();expect_pair(100,200);
        step=0;cut_at=cut;
        if(setjmp(reset_jump)==0)(void)alpha_anchor_store_manual(1,145,20,245,25);
        cut_at=-1;boot();uint32_t anchor;
        assert(alpha_anchor_store_get(1,false,&anchor));
        if(anchor==100) {expect_pair(100,200);old++;}
        else {assert(anchor==145);expect_pair(145,245);new++;}
    }
    memcpy(test_flash+CAL_OFFSET_A,snapshot,sizeof(snapshot));cut_at=-1;boot();
    inject_corruption=true;assert(!alpha_anchor_store_manual(1,145,20,245,25));expect_pair(100,200);
    inject_corruption=false;boot();expect_pair(100,200);
    assert(alpha_anchor_store_manual(1,145,20,245,25));boot();expect_pair(145,245);
    printf("target %c: cuts=%ld old=%u new=%u corruption and retry ok\n",reverse?'A':'B',total+1,old,new);
}
static void automatic_does_not_reanchor(void) {
    init_blank();assert(alpha_anchor_store_manual(1,100,20,200,25));
    uint32_t a[9]={145},b[9]={245},ta[9]={20},tb[9]={25};
    assert(calibration_store_independent_sync(1,1,a,ta,b,tb));boot();uint32_t x,t;
    assert(calibration_store_independent_get(1,false,&x,&t)&&x==145);
    assert(calibration_store_independent_get(1,true,&x,&t)&&x==245);
    assert(alpha_anchor_store_get(1,false,&x)&&x==100);
    assert(alpha_anchor_store_get(1,true,&x)&&x==200);
    AbvmVm other=vm;other.header.program_sha256[0]^=1;calibration_store_init(&other);
    assert(!alpha_anchor_store_get(1,false,&x));
    printf("automatic update keeps original anchors; different binding rejected\n");
}
static void boundary_and_corruption(void) {
    init_blank();uint32_t x;
    assert(!alpha_anchor_store_manual(0,1,1,1,1));
    assert(!alpha_anchor_store_manual(1,10000001,1,1,1));
    assert(!alpha_anchor_store_manual(1,1,0,1,1));
    assert(alpha_anchor_store_manual(1,0,20,0,25));boot();expect_pair(0,0);
    assert(alpha_anchor_store_manual(1,145,20,245,25));
    test_flash[active_offset+ALPHA_EXT_OFFSET+offsetof(AlphaAnchorExtension,anchor1)] ^= 1;
    boot();expect_pair(0,0); /* broken newer extension falls back to previous slot */
    memset(test_flash+active_offset+ALPHA_EXT_OFFSET,0xff,FLASH_PAGE_SIZE);
    boot();assert(!alpha_anchor_store_get(1,false,&x));
    printf("zero anchor and invalid inputs ok; corrupt extension falls back; erased extension yields no trusted anchor\n");
}
int main(void) {
    test_flash=malloc(PICO_FLASH_SIZE_BYTES);assert(test_flash);
    migration();run_cut(false);run_cut(true);automatic_does_not_reanchor();boundary_and_corruption();
    free(test_flash);return 0;
}
