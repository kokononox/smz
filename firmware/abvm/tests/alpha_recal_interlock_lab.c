/* HOST-ONLY lab. An in-RAM prototype, not firmware and not reboot-safe. */
#include "alpha_real_store_fixture_generated.h"
static void manual(bool corrupt) {
 guard_runtime_stop(); vm.status=ABVM_STATUS_STOPPED;
 assert(calibration_runtime_blue_long(7000)); assert(calibration_runtime_yellow_short(7001));
 bad_extension=corrupt; calibration_runtime_service(12001); bad_extension=false;
 char event[512]; assert(calibration_runtime_take_event(event,sizeof(event)));
 assert(strstr(event,corrupt?"ERR|CAL|SAVE|kind=alpha-independent":"alpha=independent"));
 assert(calibration_runtime_blue_long(12002));
}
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
 guard_runtime_lab_anchor_recalibrated(2); assert(!guard_runtime_start(20000));
 manual(true); assert(!guard_runtime_start(20000));
 manual(false); live_pair.primary_lux_tenths=100;live_pair.secondary_lux_tenths=200;
 assert(guard_runtime_start(20000));
 printf("%s: fault stops VM; failed calibration blocks, successful matching calibration permits start\n",second?"secondary":"primary");
}
static void test_missing(void) {
 fixture(); sample(false,145,1000); assert(center(false)==100); check_stop();
 manual(true); assert(!guard_runtime_start(20000));
 printf("missing anchor trips the RAM interlock upon attempted recovery\n");
}
static void test_reboot_gap(void) {
 fixture(); manual(false); boot(); start();
 sample(false,145,1000); step(6250); sample(false,190,7000); step(12250);
 sample(false,235,13000);check_stop();
 calibration_store_init(&vm); boot(); live_pair.primary_lux_tenths=100;live_pair.secondary_lux_tenths=200;
 assert(!guard_runtime_start(20000));
 assert(!guard_runtime_start_after_restart(20000));
 assert(alpha_anchor_store_manual(2,500u,20u,600u,20u));
 assert(!guard_runtime_start(20000)); /* unrelated profile cannot clear fault */
 manual(true); assert(!guard_runtime_start(20000));
 calibration_store_init(&vm); boot(); assert(!guard_runtime_start(20000));
 manual(false); assert(guard_runtime_start(20000));
 printf("committed recalibration fault survives reboot and clears after successful matching manual calibration\n");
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
static void test_legacy_v3_migration(void) {
 fixture();manual(false);assert(alpha_anchor_recal_require(1));
 /* Reproduce the previous 244-byte v3 extension and CRC in both slots. */
 unsigned converted=0;
 for(uint32_t off=0;off<PICO_FLASH_SIZE_BYTES;off+=FLASH_SECTOR_SIZE) {
  uint8_t *ext=test_flash+off+2u*FLASH_PAGE_SIZE;uint32_t magic,version;
  memcpy(&magic,ext,4);memcpy(&version,ext+4,4);
  if(magic!=0x31415849u||version!=4u)continue;
  version=3u;memcpy(ext+4,&version,4);memset(ext+12,0,4);
  ext[242]=0;ext[243]=0;uint32_t crc=lab_crc32(ext,244);memcpy(ext+12,&crc,4);converted++;
 }
 assert(converted>0);boot();uint32_t anchor=0;
 assert(alpha_anchor_store_get(1,false,&anchor)&&anchor==100u);
 assert(alpha_anchor_recal_mask()&1u);assert(!alpha_anchor_recovery_mask());
 assert(!guard_runtime_start(20000));
 assert(alpha_anchor_store_manual(1,100u,20u,200u,20u));
 boot();assert(!alpha_anchor_recal_mask());assert(!alpha_anchor_recovery_mask());
 puts("synthetic v3 fault and anchor survive migration to v4");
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
int main(void) {
 test_flash=malloc(PICO_FLASH_SIZE_BYTES);assert(test_flash);
 test_axis(false);test_axis(true);test_missing();test_reboot_gap();test_failed_fault_write_retry();
 test_erased_extension_write_rejected();
 test_recovery_transaction();test_cut_during_recovery_commit();test_legacy_v3_migration();
 test_connected_runtime_recovery();test_connected_interrupted_window();
 test_recovery_with_partial_calibration();test_connected_commit_write_failure();
 test_unmarked_bounded_save();test_cut_during_unmarked_recovery_save();
 free(test_flash);return 0;
}
