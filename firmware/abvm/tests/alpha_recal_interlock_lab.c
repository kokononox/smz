/* HOST-ONLY lab. The runtime anchor experiment is not device proof; the
 * interlock storage itself is exercised across simulated reloads here. */
#include "alpha_real_store_fixture_generated.h"
static const uint8_t calibration_order[9]={1u,2u,3u,4u,5u,6u,9u,7u,8u};
static void manual_profile(uint8_t profile,bool corrupt) {
 guard_runtime_stop(); vm.status=ABVM_STATUS_STOPPED;
 assert(profile>=1u&&profile<=9u);
 assert(calibration_runtime_blue_long(7000));
 unsigned slot=0u;
 while(calibration_order[slot]!=profile) {
  assert(calibration_runtime_blue_short(7001u+slot));
  char skipped[512];(void)calibration_runtime_take_event(skipped,sizeof(skipped));
  assert(++slot<9u);
 }
 assert(calibration_runtime_yellow_short(7100));
 bad_extension=corrupt; calibration_runtime_service(12001); bad_extension=false;
 char event[512]; assert(calibration_runtime_take_event(event,sizeof(event)));
 assert(strstr(event,corrupt?"ERR|CAL|SAVE|kind=alpha-independent":"alpha=independent"));
 assert(calibration_runtime_blue_long(12002));
}
static uint8_t pending_profile(void) {
 uint16_t mask=calibration_store_recal_required_mask();
 for(uint8_t id=1u;id<=9u;id++)
  if(mask&(uint16_t)(1u<<(id-1u)))return id;
 return 0u;
}
static void manual(bool corrupt) { manual_profile(1u,corrupt); }
static void start(void) {
 live_pair.primary_lux_tenths=100; live_pair.secondary_lux_tenths=200;
 assert(guard_runtime_start(0)); guard_runtime_observe_pair(&vm,100,200,0);
 guard_runtime_observe_pair(&vm,100,200,1); assert(guard_runtime_active_profile()==1);
 vm.status=ABVM_STATUS_RUNNING; vm.route_id=5;
 GuardRuntimeEvent event; while(guard_runtime_take_event(&event)){}
}
static void sample(bool second,uint32_t value,uint32_t start_time) {
 if(second) live_pair.secondary_lux_tenths=value; else live_pair.primary_lux_tenths=value;
 for(uint32_t t=start_time;t<=start_time+5000;t+=250)step(t);
}
static void check_stop(void) {
 assert(vm.status==ABVM_STATUS_STOPPED); assert(!guard_runtime_running());
 GuardRuntimeEvent e; assert(guard_runtime_take_event(&e));
 assert(e.type==GUARD_EVENT_SENSOR_INTERLOCK);
 assert(!strcmp(e.reason,"anchor-recalibration-required"));
 assert(!guard_runtime_start(20000));
 assert(!guard_runtime_start_after_restart(20000));
}
static void test_axis(bool second) {
 fixture(); manual(false); boot(); start();
 uint32_t base=second?200:100;
 sample(second,base+45,1000); assert(center(second)==base+45); step(6250);
 sample(second,base+90,7000); assert(center(second)==base+90); step(12250);
 sample(second,base+135,13000); assert(center(second)==base+90); check_stop();
 assert(calibration_store_recal_required_mask()&&
        (calibration_store_recal_required_mask()&
         (uint16_t)(calibration_store_recal_required_mask()-1u))==0u);
 uint8_t affected=pending_profile();assert(affected);
 assert(calibration_store_recal_required_mask()&
        (uint16_t)(1u<<(affected-1u)));
 uint8_t wrong=affected==9u?1u:(uint8_t)(affected+1u);
 guard_runtime_lab_anchor_recalibrated(wrong); assert(!guard_runtime_start(20000));
 manual_profile(affected,true); assert(!guard_runtime_start(20000));
 assert(calibration_store_recal_required_mask()&
        (uint16_t)(1u<<(affected-1u)));
 manual_profile(affected,false);
 assert(!(calibration_store_recal_required_mask()&
         (uint16_t)(1u<<(affected-1u))));
 live_pair.primary_lux_tenths=100;live_pair.secondary_lux_tenths=200;
 assert(guard_runtime_start(20000));
 printf("%s: fault stops VM; failed calibration blocks, successful matching calibration permits start\n",second?"secondary":"primary");
}
static void test_missing(void) {
 fixture(); sample(false,145,1000); assert(center(false)==100); check_stop();
 manual(true); assert(!guard_runtime_start(20000));
 assert(calibration_store_recal_required_mask()!=0u);
 printf("missing anchor persists a manual-recalibration requirement\n");
}
static void test_reboot_gap(void) {
 fixture(); manual(false); boot(); start();
 sample(false,145,1000); step(6250); sample(false,190,7000); step(12250);
 sample(false,235,13000);check_stop();
 uint16_t pending=calibration_store_recal_required_mask();
 assert(pending&&(pending&(uint16_t)(pending-1u))==0u&&!(pending&(1u<<9u)));
 uint8_t affected=pending_profile();assert(affected);
 boot(); live_pair.primary_lux_tenths=100;live_pair.secondary_lux_tenths=200;
 assert(calibration_store_recal_required_mask()==pending);
 manual_profile(affected,false);
 assert(!(calibration_store_recal_required_mask()&
          (uint16_t)(1u<<(affected-1u))));
 assert(guard_runtime_start(20000));
 printf("PASS reboot: only affected profile remains locked until manual recalibration\n");
}
static void test_failed_fault_write_retry(void) {
 fixture(); manual(false); boot(); start();
 sample(false,145,1000); step(6250); sample(false,190,7000); step(12250);
 bad_extension=true; sample(false,235,13000); check_stop();
 assert(alpha_anchor_recal_mask()==0u);
 unsigned before=erase_calls;
 guard_runtime_service(&vm,20000); assert(erase_calls==before);
 bad_extension=false; guard_runtime_service(&vm,23000);
 assert(alpha_anchor_recal_mask()&1u);
 calibration_store_init(&vm); boot(); assert(!guard_runtime_start(24000));
 manual(false); live_pair.primary_lux_tenths=100; live_pair.secondary_lux_tenths=200;
 assert(guard_runtime_start(25000));
 printf("failed fault write keeps RAM lock; bounded retry commits after stop\n");
}
static void test_erased_extension_write_rejected(void) {
 fixture(); manual(false);
 assert(alpha_anchor_recal_mask()==0u);
 drop_extension=true;
 assert(!alpha_anchor_recal_require(1));
 drop_extension=false;
 assert(alpha_anchor_recal_mask()==0u); /* RAM rolls back after failed write */
 assert(alpha_anchor_recal_require(1));
 assert(alpha_anchor_recal_mask()&1u);
 printf("erased extension is not accepted as a successful fault write; retry succeeds\n");
}
/* Characterize a known fail-open reboot gap, not an acceptable release test. */
static void test_cut_before_fault_commit_gap(void) {
 fixture();manual(false);assert(calibration_store_recal_required_mask()==0u);
 flash_step=0;cut_at=4096;
 if(setjmp(reset_jump)==0) (void)calibration_store_recal_required_mark(1u);
 cut_at=-1;calibration_store_init(&vm);boot();
 assert(calibration_store_recal_required_mask()==0u);
 puts("KNOWN BLOCKER: cut before fault commit can reload old record without fault lock");
}
/* Compare actual mocked flash contents before a fault and after an immediate
 * cut at the first erase step. These two histories are indistinguishable to
 * a boot routine that has only flash. This is a characterization, not a fix. */
static void test_fault_cut_zero_is_indistinguishable(void) {
 fixture();manual(false);assert(calibration_store_recal_required_mask()==0u);
 uint8_t *before=malloc(PICO_FLASH_SIZE_BYTES);assert(before);
 memcpy(before,test_flash,PICO_FLASH_SIZE_BYTES);
 flash_step=0;cut_at=0;
 if(setjmp(reset_jump)==0) {
  (void)calibration_store_recal_required_mark(1u);
  assert(!"expected injected reset at first flash step");
 }
 cut_at=-1;
 assert(memcmp(before,test_flash,PICO_FLASH_SIZE_BYTES)==0);
 free(before);boot();
 assert(calibration_store_recal_required_mask()==0u);
 live_pair.primary_lux_tenths=100u;live_pair.secondary_lux_tenths=200u;
 assert(guard_runtime_start(20000u)); /* Guard-only, not the entire main path */
 puts("CHARACTERIZED: pre-write cut leaves identical flash and Guard allows matching mock pair");
}
/* Drive the actual sampled recovery path beyond its manual anchor. A cut on
 * the first flash step leaves no persistent evidence of the new fault. */
static void test_runtime_fault_cut_before_first_write(void) {
 fixture(); manual(false); boot(); start();
 sample(false,145u,1000u); step(6250u);
 sample(false,190u,7000u); step(12250u);
 assert(center(false)==190u);
 uint32_t saved_primary=stored(false),saved_secondary=stored(true);
 uint8_t *before=malloc(PICO_FLASH_SIZE_BYTES); assert(before);
 memcpy(before,test_flash,PICO_FLASH_SIZE_BYTES);
 flash_step=0; cut_at=0;
 if(setjmp(reset_jump)==0) {
  sample(false,235u,13000u);
  assert(!"expected power cut during runtime fault persistence");
 }
 cut_at=-1;
 assert(memcmp(before,test_flash,PICO_FLASH_SIZE_BYTES)==0);free(before);
 vm.status=ABVM_STATUS_STOPPED; boot();
 assert(calibration_store_recal_required_mask()==0u);
 live_pair.primary_lux_tenths=saved_primary;
 live_pair.secondary_lux_tenths=saved_secondary;
 assert(guard_runtime_start(20000u));
 puts("CHARACTERIZED: real mock runtime fault cut before write loses fault evidence; Guard restarts on a matching pair");
}
/* Exercise the EXISTING recalibration mask as a storage probe for a future
 * pre-arm design. This does not integrate or bypass main's start gate. */
static void test_prearm_storage_cut_probe(void) {
 static const long cuts[]={0,1,2048,4095,4096,4097,4200,4351,4352,4500,4700,4863,4864,5000};
 fixture();manual(false);
 uint8_t *clean=malloc(PICO_FLASH_SIZE_BYTES),*armed=malloc(PICO_FLASH_SIZE_BYTES);
 assert(clean&&armed);memcpy(clean,test_flash,PICO_FLASH_SIZE_BYTES);
 assert(calibration_store_recal_required_mark(1u));
 memcpy(armed,test_flash,PICO_FLASH_SIZE_BYTES);
 for(volatile size_t i=0;i<sizeof(cuts)/sizeof(cuts[0]);i++) {
  memcpy(test_flash,clean,PICO_FLASH_SIZE_BYTES);cut_at=-1;boot();
  assert(calibration_store_recal_required_mask()==0u);
  volatile bool returned=false;
  flash_step=0;cut_at=cuts[i];
  if(setjmp(reset_jump)==0)returned=calibration_store_recal_required_mark(1u);
  cut_at=-1;boot();uint16_t mask=calibration_store_recal_required_mask();
  assert(mask==0u||mask==1u);
  if(returned)assert(mask==1u); /* output may only begin after verified success */
 }
 for(volatile size_t i=0;i<sizeof(cuts)/sizeof(cuts[0]);i++) {
  memcpy(test_flash,armed,PICO_FLASH_SIZE_BYTES);cut_at=-1;boot();
  assert(calibration_store_recal_required_mask()==1u);
  volatile bool returned=false;
  flash_step=0;cut_at=cuts[i];
  if(setjmp(reset_jump)==0)returned=calibration_store_recal_required_clear(1u);
  cut_at=-1;boot();uint16_t mask=calibration_store_recal_required_mask();
  assert(mask==0u||mask==1u);
  if(returned)assert(mask==0u);
 }
 free(clean);free(armed);
 puts("PREARM STORAGE PROBE: 14 modeled cut points each for arm/clear return old or new; no runtime integration");
}
/* Host-only characterization: the existing recalibration mask is a storage
 * stand-in, NOT an implementable pre-arm flag. Main blocks on this mask and
 * it must not be cleared to grant permission. No outputs or real power cuts. */
static void test_prearm_transfer_storage_cut_probe(void) {
 fixture();manual(false);boot();
 assert(calibration_store_recal_required_mark(1u));
 uint8_t *one=malloc(PICO_FLASH_SIZE_BYTES),*both=malloc(PICO_FLASH_SIZE_BYTES);
 assert(one&&both);memcpy(one,test_flash,PICO_FLASH_SIZE_BYTES);
 assert(calibration_store_recal_required_mark(2u));
 assert(calibration_store_recal_required_mask()==3u);
 memcpy(both,test_flash,PICO_FLASH_SIZE_BYTES);
 for(volatile long point=0;point<=4865;point++) {
  memcpy(test_flash,one,PICO_FLASH_SIZE_BYTES);cut_at=-1;boot();
  assert(calibration_store_recal_required_mask()==1u);
  volatile bool returned=false;flash_step=0;cut_at=point;
  if(setjmp(reset_jump)==0)returned=calibration_store_recal_required_mark(2u);
  cut_at=-1;boot();uint16_t mask=calibration_store_recal_required_mask();
  assert(mask==1u||mask==3u); /* old remains protected until new commits */
  if(returned)assert(mask==3u);
 }
 for(volatile long point=0;point<=4865;point++) {
  memcpy(test_flash,both,PICO_FLASH_SIZE_BYTES);cut_at=-1;boot();
  assert(calibration_store_recal_required_mask()==3u);
  volatile bool returned=false;flash_step=0;cut_at=point;
  if(setjmp(reset_jump)==0)returned=calibration_store_recal_required_clear(1u);
  cut_at=-1;boot();uint16_t mask=calibration_store_recal_required_mask();
  assert(mask==2u||mask==3u); /* new remains protected throughout cleanup */
  if(returned)assert(mask==2u);
 }
 free(one);free(both);
 puts("PREARM TRANSFER STORAGE PROBE: 4866 byte-step cut points each, old or new with active marker protected; no runtime integration");
}
/* Negative control: show why storage atomicity is not enough. The marker is
 * deliberately used as a surrogate after Guard start; the real start gate
 * rejects this marker. This is a mocked characterization, not a bypass. */
static void test_unintegrated_transition_gap(void) {
 fixture();manual(false);boot();start();
 assert(calibration_store_recal_required_mark(1u));
 live_pair.primary_lux_tenths=500u;live_pair.secondary_lux_tenths=600u;
 guard_runtime_observe_pair(&vm,500u,600u,1000u);
 guard_runtime_observe_pair(&vm,500u,600u,2000u);
 assert(guard_runtime_active_profile()==2u);
 assert(calibration_store_recal_required_mask()==1u);
 puts("KNOWN TRANSITION GAP: mock Guard enters profile 2 while surrogate marker covers only profile 1; no real pre-arm integration");
}
static void test_prearmed_fault_runtime_probe(void) {
 fixture(); manual(false);boot();
 /* Deliberately invoke the lower-level Guard directly: real start_control
  * blocks on this mask. A dedicated marker/state machine is required. */
 assert(calibration_store_recal_required_mark(1u));start();
 sample(false,145u,1000u);step(6250u);
 sample(false,190u,7000u);step(12250u);
 flash_step=0;cut_at=0;
 if(setjmp(reset_jump)==0) {
  sample(false,235u,13000u);
  assert(!"expected cut in anchor-fault write");
 }
 cut_at=-1;vm.status=ABVM_STATUS_STOPPED;boot();
 assert(calibration_store_recal_required_mask()&1u);
 puts("PREARM RUNTIME PROBE: earlier marker survives cut during fault; main start gate not exercised");
}
static void test_recovery_transaction(void) {
 for(unsigned second=0;second<2;second++) {
  fixture(); manual(false);
  uint32_t orig=second?200u:100u;
  assert(!alpha_anchor_recovery_commit(1,second,orig+45u));
  assert(alpha_anchor_recovery_begin(1,second));
  assert(!alpha_anchor_recovery_begin(1,second));
  boot();assert(alpha_anchor_recovery_mask()&1u);
  assert(!guard_runtime_start(20000));
  assert(!alpha_anchor_recovery_commit(1,!second,orig+45u));
  assert(!alpha_anchor_recovery_commit(1,second,orig+101u));
  assert(alpha_anchor_recovery_mask()&1u);
  bad_extension=true;assert(!alpha_anchor_recovery_commit(1,second,orig+45u));bad_extension=false;
  assert(alpha_anchor_recovery_mask()&1u);assert(stored(second)==orig);
  assert(alpha_anchor_recovery_commit(1,second,orig+45u));
  boot();assert(!alpha_anchor_recovery_mask());assert(stored(second)==orig+45u);
  uint32_t anchor=0;assert(alpha_anchor_store_get(1,second,&anchor)&&anchor==orig);
  assert(alpha_anchor_recovery_begin(1,second));
  assert(alpha_anchor_store_manual(1,100u,20u,200u,20u));
  boot();assert(!alpha_anchor_recovery_mask());
 }
 puts("pending recovery survives restart; atomic commit or manual calibration clears it");
}
static void test_cut_during_recovery_commit(void) {
 static const long cuts[]={0,1000,4095,4096,4200,4351,4352,4500,4863,4864};
 fixture();manual(false);assert(alpha_anchor_recovery_begin(1,false));
 uint8_t *image=malloc(PICO_FLASH_SIZE_BYTES);assert(image);
 memcpy(image,test_flash,PICO_FLASH_SIZE_BYTES);
 for(unsigned i=0;i<sizeof(cuts)/sizeof(cuts[0]);i++) {
  memcpy(test_flash,image,PICO_FLASH_SIZE_BYTES);cut_at=-1;boot();
  assert(alpha_anchor_recovery_mask()&1u);assert(stored(false)==100u);
  flash_step=0;cut_at=cuts[i];
  if(setjmp(reset_jump)==0)(void)alpha_anchor_recovery_commit(1,false,145u);
  cut_at=-1;boot();
  uint32_t c=stored(false);uint16_t pending=alpha_anchor_recovery_mask();
  assert((c==100u&&(pending&1u))||(c==145u&&!(pending&1u)));
  if(pending)assert(!guard_runtime_start(20000));
  assert(stored(true)==200u);
 }
 free(image);puts("modeled commit cuts return old+pending or new+clear");
}
static uint32_t lab_crc32(const uint8_t *data,size_t n) {
 uint32_t crc=0xffffffffu;
 while(n--){crc^=*data++;for(unsigned j=0;j<8;j++)crc=(crc>>1)^(0xedb88320u & (uint32_t)-(int32_t)(crc&1u));}
 return crc^0xffffffffu;
}
/* Synthetic legacy layouts: v1 with independent extension + 16-byte state,
 * v2 anchor + 16-byte state, and v4 anchor + recovery masks. */
static void test_prior_layout_migration(void) {
 for(unsigned legacy=1u;legacy<=4u;legacy++) {
  if(legacy==3u)continue; /* v3 is covered separately */
  fixture();manual(false);
  if(legacy==4u) assert(alpha_anchor_recovery_begin(1u,false));
  else assert(calibration_store_recal_required_mark(1u));
  unsigned converted=0;
  for(uint32_t off=0;off<PICO_FLASH_SIZE_BYTES;off+=FLASH_SECTOR_SIZE) {
   uint8_t *ext=test_flash+off+2u*FLASH_PAGE_SIZE;uint32_t magic,version,seq;
   memcpy(&magic,ext,4);memcpy(&version,ext+4,4);
   if(magic!=0x31415849u||version!=5u)continue;
   memcpy(&seq,ext+8,4);version=legacy;memcpy(ext+4,&version,4);
   size_t len=legacy==1u?164u:legacy==2u?240u:248u;
   if(legacy==4u){ext[246]=0u;ext[247]=0u;}
   memset(ext+12,0,4);uint32_t crc=lab_crc32(ext,len);memcpy(ext+12,&crc,4);
   if(legacy!=4u) {
    memset(ext+len,0xff,FLASH_PAGE_SIZE-len);
    uint8_t state[16]={0};uint32_t state_magic=0x31525849u;
    uint16_t mask=1u;memcpy(state,&state_magic,4);memcpy(state+4,&seq,4);
    memcpy(state+8,&mask,2);crc=lab_crc32(state,sizeof(state));
    memcpy(state+12,&crc,4);memcpy(ext+len,state,sizeof(state));
   }
   converted++;
  }
  assert(converted>0);calibration_store_init(&vm);boot();
  assert(stored(false)==100u&&stored(true)==200u);
  if(legacy==4u) {
   uint32_t anchor=0;assert(alpha_anchor_store_get(1u,false,&anchor)&&anchor==100u);
   assert(alpha_anchor_recovery_mask()&1u);
   assert(alpha_anchor_recovery_commit(1u,false,145u));
   calibration_store_init(&vm);boot();assert(stored(false)==145u);
  } else {
   assert(calibration_store_recal_required_mask()&1u);
   assert(calibration_store_recal_required_mark(2u));
   calibration_store_init(&vm);boot();
   assert((calibration_store_recal_required_mask()&3u)==3u);
   assert(stored(false)==100u&&stored(true)==200u);
  }
 }
 puts("synthetic v1, v2 and v4 layouts migrate without losing tested data or locks");
}
static void test_legacy_v3_migration(void) {
 fixture();manual(false);assert(alpha_anchor_recal_require(1));
 /* Reproduce the previous 244-byte v3 extension and CRC in both slots. */
 unsigned converted=0;
 for(uint32_t off=0;off<PICO_FLASH_SIZE_BYTES;off+=FLASH_SECTOR_SIZE) {
  uint8_t *ext=test_flash+off+2u*FLASH_PAGE_SIZE;uint32_t magic,version;
  memcpy(&magic,ext,4);memcpy(&version,ext+4,4);
  if(magic!=0x31415849u||version!=5u)continue;
  version=3u;memcpy(ext+4,&version,4);memset(ext+12,0,4);
  ext[242]=0;ext[243]=0;uint32_t crc=lab_crc32(ext,244);memcpy(ext+12,&crc,4);converted++;
 }
 assert(converted>0);boot();uint32_t anchor=0;
 assert(alpha_anchor_store_get(1,false,&anchor)&&anchor==100u);
 assert(alpha_anchor_recal_mask()&1u);assert(!alpha_anchor_recovery_mask());
 assert(!guard_runtime_start(20000));
 assert(alpha_anchor_store_manual(1,100u,20u,200u,20u));
 boot();assert(!alpha_anchor_recal_mask());assert(!alpha_anchor_recovery_mask());
 puts("synthetic v3 fault and anchor survive migration to v5");
}
static void test_connected_runtime_recovery(void) {
 for(unsigned secondary=0;secondary<2;secondary++) {
  fixture();manual(false);boot();start();
  uint32_t initial=secondary?200u:100u;
  if(secondary)live_pair.secondary_lux_tenths=initial+45u;
  else live_pair.primary_lux_tenths=initial+45u;
  unsigned old_erases=erase_calls;
  step(1000);assert(!alpha_anchor_recovery_mask());
  for(uint32_t t=1250;t<6000;t+=250) {
   step(t);assert(stored(secondary)==initial);
   assert(erase_calls==old_erases);
  }
  step(6000);assert(vm.status==ABVM_STATUS_RUNNING);
  assert(!alpha_anchor_recovery_mask());
  assert(calibration_runtime_alpha_recovery_persistence_pending());
  assert(center(secondary)==initial+45u&&stored(secondary)==initial);
  guard_runtime_stop();vm.status=ABVM_STATUS_STOPPED;vm.pending_release=0u;
  assert(!guard_runtime_start(6010));
  unsigned stopped_erases=erase_calls;
  mock_keyboard_busy=true;calibration_runtime_service(6010);
  assert(erase_calls==stopped_erases&&
         calibration_runtime_alpha_recovery_persistence_pending());
  mock_keyboard_busy=false;mock_mouse_busy=true;
  calibration_runtime_service(6011);
  assert(erase_calls==stopped_erases&&
         calibration_runtime_alpha_recovery_persistence_pending());
  mock_mouse_busy=false;mock_mouse_releasing=true;
  calibration_runtime_service(6012);
  assert(erase_calls==stopped_erases&&
         calibration_runtime_alpha_recovery_persistence_pending());
  mock_mouse_releasing=false;calibration_runtime_service(6013);
  assert(!calibration_runtime_alpha_recovery_persistence_pending());
  assert(stored(secondary)==initial+45u);
  boot();assert(center(secondary)==initial+45u);
 }
 puts("connected runtime samples in RAM; commits the bounded candidate after stop");
}
static void test_recovery_with_partial_calibration(void) {
 for(unsigned secondary=0;secondary<2;secondary++) {
  fixture_calibration_mask=1u;fixture();fixture_calibration_mask=0x1ffu;
  manual(false);boot();start();
  live_pair.primary_lux_tenths=secondary?100u:145u;
  live_pair.secondary_lux_tenths=secondary?245u:200u;
  for(uint32_t t=1000;t<6000;t+=250) {
   step(t);assert(center(secondary)==(secondary?200u:100u));
  }
  step(6000);assert(center(secondary)==(secondary?245u:145u));
  assert(calibration_runtime_alpha_recovery_persistence_pending());
  assert(guard_runtime_independent_calibration_mask(false)==1u);
  assert(guard_runtime_independent_calibration_mask(true)==1u);
  guard_runtime_stop();vm.status=ABVM_STATUS_STOPPED;vm.pending_release=0u;
  calibration_runtime_service(6010);
  assert(!calibration_runtime_alpha_recovery_persistence_pending());
  boot();
  assert(center(secondary)==(secondary?245u:145u));
  assert(guard_runtime_independent_calibration_mask(false)==1u);
  assert(guard_runtime_independent_calibration_mask(true)==1u);
  bool calibrated=false;uint32_t c=0u,tol=0u;
  assert(guard_runtime_get_profile_independent_calibration(2u,false,
      &c,&tol,&calibrated)&&!calibrated);
  assert(guard_runtime_get_profile_independent_calibration(2u,true,
      &c,&tol,&calibrated)&&!calibrated);
 }
 puts("one calibrated profile recovers either worn sensor without calibrating the other eight");
}
static void test_connected_interrupted_window(void) {
 fixture();manual(false);boot();start();live_pair.primary_lux_tenths=145;
 unsigned old_erases=erase_calls;
 step(1000);assert(!alpha_anchor_recovery_mask());
 live_pair.primary_lux_tenths=100;step(1250);
 assert(!alpha_anchor_recovery_mask());assert(stored(false)==100u);
 assert(erase_calls==old_erases);
 assert(vm.status==ABVM_STATUS_RUNNING);
 live_pair.primary_lux_tenths=145;step(1500);
 assert(!alpha_anchor_recovery_mask());assert(stored(false)==100u);
 boot();assert(!calibration_runtime_alpha_recovery_persistence_pending());
 live_pair.primary_lux_tenths=145;live_pair.secondary_lux_tenths=200;
 assert(!guard_runtime_start(20000)); /* stale center fails start preflight */
 live_pair.primary_lux_tenths=100;
 assert(guard_runtime_start(20001));
 puts("interrupted window causes no flash write; old center remains restart-safe");
}
static void test_connected_commit_write_failure(void) {
 fixture();manual(false);boot();start();live_pair.primary_lux_tenths=145;
 for(uint32_t t=1000;t<6000;t+=250)step(t);
 assert(!alpha_anchor_recovery_mask());step(6000);
 assert(calibration_runtime_alpha_recovery_persistence_pending());
 guard_runtime_stop();vm.status=ABVM_STATUS_STOPPED;vm.pending_release=0u;
 bad_extension=true;calibration_runtime_service(6010);bad_extension=false;
 assert(calibration_runtime_alpha_recovery_persistence_pending());
 assert(stored(false)==100u);assert(!guard_runtime_start(6011));
 calibration_runtime_service(11010);
 assert(!calibration_runtime_alpha_recovery_persistence_pending());
 assert(stored(false)==145u);boot();assert(center(false)==145u);
 puts("failed deferred commit holds the RAM start interlock until retry succeeds");
}
static void test_unmarked_bounded_save(void) {
 for(unsigned second=0;second<2;second++) {
  fixture();manual(false);uint32_t orig=second?200u:100u;
  assert(!alpha_anchor_recovery_save(1u,second,orig+101u));
  assert(stored(second)==orig);
  bad_extension=true;
  assert(!alpha_anchor_recovery_save(1u,second,orig+45u));
  bad_extension=false;
  assert(stored(second)==orig);
  assert(alpha_anchor_recovery_save(1u,second,orig+45u));
  assert(stored(second)==orig+45u);
  assert(alpha_anchor_recovery_mask()==0u);
 }
 puts("deferred save is bounded, atomic, and needs no pre-sampling flash marker");
}
static void test_cut_during_unmarked_recovery_save(void) {
 static const long cuts[]={0,1000,4095,4096,4200,4351,4352,4500,4863,4864};
 fixture();manual(false);
 uint8_t *image=malloc(PICO_FLASH_SIZE_BYTES);assert(image);
 memcpy(image,test_flash,PICO_FLASH_SIZE_BYTES);
 for(unsigned i=0;i<sizeof(cuts)/sizeof(cuts[0]);i++) {
  memcpy(test_flash,image,PICO_FLASH_SIZE_BYTES);
  cut_at=-1;boot();assert(stored(false)==100u);
  flash_step=0;cut_at=cuts[i];
  if(setjmp(reset_jump)==0)(void)alpha_anchor_recovery_save(1u,false,145u);
  cut_at=-1;boot();
  uint32_t c=stored(false);
  assert(c==100u||c==145u);
  assert(stored(true)==200u);
  assert(alpha_anchor_recovery_mask()==0u);
 }
 free(image);
 puts("modeled save cuts reload old or new center without a persistent recovery marker");
}
/* Unequal axis masks cannot support a joint decision. Neither the five-second
 * recovery window nor a center update may bypass that uncertainty. */
static void test_recovery_rejects_unequal_masks(void) {
 for(unsigned secondary=0;secondary<2;secondary++) {
  fixture_calibration_mask=1u;fixture();fixture_calibration_mask=0x1ffu;
  manual(false);boot();start();
  uint32_t x[9]={100u,500u},y[9]={200u,600u},n[9]={20u,20u};
  assert(guard_runtime_set_independent_calibrations_mask(
      secondary?0u:2u,x,n,secondary?2u:0u,y,n));
  assert(guard_runtime_independent_calibration_mask(false)!=
         guard_runtime_independent_calibration_mask(true));
  if(secondary) live_pair.secondary_lux_tenths=245u;
  else live_pair.primary_lux_tenths=145u;
  /* Isolate the collector too: even if Guard is not serviced, five seconds
   * of fresh samples must not authorize a center update or deferred save. */
  for(uint32_t t=1000u;t<=6000u;t+=250u)
   calibration_runtime_service(t);
  assert(center(false)==100u&&center(true)==200u);
  assert(!calibration_runtime_alpha_recovery_persistence_pending());
  step(7000u);step(8000u);
  assert(vm.status==ABVM_STATUS_STOPPED&&!guard_runtime_running());
  GuardRuntimeEvent e;assert(guard_runtime_take_event(&e));
  assert(e.type==GUARD_EVENT_SENSOR_INTERLOCK);
  assert(!strcmp(e.reason,"joint-sensors-unclear"));
 }
 puts("unequal calibration masks stop and never recover either axis");
}
int main(void) {
 test_flash=malloc(PICO_FLASH_SIZE_BYTES);assert(test_flash);
 test_axis(false);test_axis(true);test_missing();test_reboot_gap();test_failed_fault_write_retry();
 test_erased_extension_write_rejected();test_cut_before_fault_commit_gap();test_fault_cut_zero_is_indistinguishable();test_runtime_fault_cut_before_first_write();test_prearm_storage_cut_probe();test_prearm_transfer_storage_cut_probe();test_unintegrated_transition_gap();test_prearmed_fault_runtime_probe();
 test_recovery_transaction();test_cut_during_recovery_commit();test_legacy_v3_migration();test_prior_layout_migration();
 test_recovery_rejects_unequal_masks();
 test_connected_runtime_recovery();test_connected_interrupted_window();
 test_recovery_with_partial_calibration();test_connected_commit_write_failure();
 test_unmarked_bounded_save();test_cut_during_unmarked_recovery_save();
 free(test_flash);return 0;
}
