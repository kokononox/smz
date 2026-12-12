#include "calibration_store.h"
#include "optical_epoch.h"
#include <stddef.h>
#include <string.h>
#include "hardware/flash.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"

#define CAL_MAGIC 0x314c4143u
#define CAL_VERSION 15u
#define LIGHT_PROFILE_COUNT 9u
#define SOUND_PROFILE_COUNT 3u
#define CAL_SLOT_SIZE FLASH_SECTOR_SIZE
#define CAL_AREA_SIZE (2u * CAL_SLOT_SIZE)
#define CAL_OFFSET_A (PICO_FLASH_SIZE_BYTES - CAL_AREA_SIZE)
#define CAL_OFFSET_B (PICO_FLASH_SIZE_BYTES - CAL_SLOT_SIZE)

typedef struct LegacyCalibrationPayloadV4 {
    uint8_t binding[32];
    uint16_t light_mask;
    uint8_t sound_mask;
    uint8_t cycle_armed;
    uint8_t cycle_count;
    uint32_t light_low[LIGHT_PROFILE_COUNT];
    uint32_t light_high[LIGHT_PROFILE_COUNT];
    uint16_t sound_threshold[SOUND_PROFILE_COUNT];
    uint16_t sound_minimum[SOUND_PROFILE_COUNT];
    uint16_t sound_silence[SOUND_PROFILE_COUNT];
    uint16_t sound_peak[SOUND_PROFILE_COUNT];
} LegacyCalibrationPayloadV4;
typedef struct LegacyCalibrationPayloadV7 {
    uint8_t binding[32];
    uint16_t light_mask;
    uint8_t sound_mask,cycle_armed,cycle_count;
    uint32_t light_low[LIGHT_PROFILE_COUNT],light_high[LIGHT_PROFILE_COUNT];
    uint16_t sound_threshold[SOUND_PROFILE_COUNT],sound_minimum[SOUND_PROFILE_COUNT];
    uint16_t sound_silence[SOUND_PROFILE_COUNT],sound_peak[SOUND_PROFILE_COUNT];
    uint8_t shift_attempts,shift_target;
    /* bit0 host asleep at last observation, bit1 a wake was still owed */
    uint8_t wake_flags;
    uint8_t wake_recovery;
    uint16_t wake_next_start;
    /* Learned cold start of this machine, in seconds; 0 = never measured.  It
     * lands in the two bytes v6 left as trailing padding, so a v6 record and a v7
     * record are the same size and the migration is a copy of the named fields. */
    uint16_t host_boot_s;
} LegacyCalibrationPayloadV7;
typedef struct LegacyCalibrationRecordV7 {
    uint32_t magic;uint16_t version,size;uint32_t sequence,crc32;
    LegacyCalibrationPayloadV7 payload;
} LegacyCalibrationRecordV7;
typedef struct ShiftCalibrationBank {
    uint16_t light_mask;
    uint32_t light_low[LIGHT_PROFILE_COUNT],light_high[LIGHT_PROFILE_COUNT];
    uint32_t light_center[LIGHT_PROFILE_COUNT];
    uint16_t light_center_mask,light_default_tolerance;
    uint32_t dual_mean_center_half_tenths[LIGHT_PROFILE_COUNT];
    int32_t dual_difference_center_tenths[LIGHT_PROFILE_COUNT];
    uint16_t dual_light_center_mask;
    uint32_t dual_mean_tolerance_half_tenths[LIGHT_PROFILE_COUNT];
    uint32_t dual_difference_tolerance_tenths[LIGHT_PROFILE_COUNT];
    uint16_t dual_light_tolerance_mask,legacy_v10_padding;
    uint16_t photocell_center_mask,photocell_tolerance_mask;
    uint16_t photocell_adc_center[LIGHT_PROFILE_COUNT],photocell_adc_tolerance[LIGHT_PROFILE_COUNT];
    uint16_t photocell2_center_mask,photocell2_tolerance_mask;
    uint16_t photocell2_adc_center[LIGHT_PROFILE_COUNT],photocell2_adc_tolerance[LIGHT_PROFILE_COUNT];
    uint16_t photocell3_center_mask,photocell3_tolerance_mask;
    uint16_t photocell3_adc_center[LIGHT_PROFILE_COUNT],photocell3_adc_tolerance[LIGHT_PROFILE_COUNT];
} ShiftCalibrationBank;
#define CAL_V13_FIELDS \
    uint8_t binding[32]; \
    uint16_t light_mask; \
    uint8_t sound_mask,cycle_armed,cycle_count; \
    uint32_t light_low[LIGHT_PROFILE_COUNT],light_high[LIGHT_PROFILE_COUNT]; \
    uint16_t sound_threshold[SOUND_PROFILE_COUNT],sound_minimum[SOUND_PROFILE_COUNT]; \
    uint16_t sound_silence[SOUND_PROFILE_COUNT],sound_peak[SOUND_PROFILE_COUNT]; \
    uint8_t shift_attempts,shift_target,wake_flags,wake_recovery; \
    uint16_t wake_next_start,host_boot_s; \
    uint32_t light_center[LIGHT_PROFILE_COUNT]; \
    uint16_t light_center_mask,light_default_tolerance; \
    uint32_t dual_mean_center_half_tenths[LIGHT_PROFILE_COUNT]; \
    int32_t dual_difference_center_tenths[LIGHT_PROFILE_COUNT]; \
    uint16_t dual_light_center_mask; \
    uint32_t dual_mean_tolerance_half_tenths[LIGHT_PROFILE_COUNT]; \
    uint32_t dual_difference_tolerance_tenths[LIGHT_PROFILE_COUNT]; \
    uint16_t dual_light_tolerance_mask,legacy_v10_padding; \
    uint16_t photocell_center_mask,photocell_tolerance_mask; \
    uint16_t photocell_adc_center[LIGHT_PROFILE_COUNT],photocell_adc_tolerance[LIGHT_PROFILE_COUNT]; \
    uint16_t photocell2_center_mask,photocell2_tolerance_mask; \
    uint16_t photocell2_adc_center[LIGHT_PROFILE_COUNT],photocell2_adc_tolerance[LIGHT_PROFILE_COUNT]; \
    uint16_t photocell3_center_mask,photocell3_tolerance_mask; \
    uint16_t photocell3_adc_center[LIGHT_PROFILE_COUNT],photocell3_adc_tolerance[LIGHT_PROFILE_COUNT];
typedef struct LegacyCalibrationPayloadV13 { CAL_V13_FIELDS } LegacyCalibrationPayloadV13;
typedef struct LegacyCalibrationRecordV13 {
    uint32_t magic;uint16_t version,size;uint32_t sequence,crc32;
    LegacyCalibrationPayloadV13 payload;
} LegacyCalibrationRecordV13;
typedef struct LegacyCalibrationPayloadV14 {
    CAL_V13_FIELDS
    ShiftCalibrationBank day_bank,night_bank;
} LegacyCalibrationPayloadV14;
typedef struct LegacyCalibrationRecordV14 {
    uint32_t magic;uint16_t version,size;uint32_t sequence,crc32;
    LegacyCalibrationPayloadV14 payload;
} LegacyCalibrationRecordV14;
typedef struct CalibrationPayload {
    CAL_V13_FIELDS
    ShiftCalibrationBank day_bank,night_bank;
    uint8_t handoff_wait,handoff_origin;
} CalibrationPayload;
#undef CAL_V13_FIELDS
_Static_assert(offsetof(CalibrationPayload,handoff_wait)==
               sizeof(LegacyCalibrationPayloadV14),
               "v14 calibration payload must remain the exact v15 prefix");
typedef struct LegacyCalibrationPayloadV12 {
    uint8_t binding[32];
    uint16_t light_mask;
    uint8_t sound_mask,cycle_armed,cycle_count;
    uint32_t light_low[LIGHT_PROFILE_COUNT],light_high[LIGHT_PROFILE_COUNT];
    uint16_t sound_threshold[SOUND_PROFILE_COUNT],sound_minimum[SOUND_PROFILE_COUNT];
    uint16_t sound_silence[SOUND_PROFILE_COUNT],sound_peak[SOUND_PROFILE_COUNT];
    uint8_t shift_attempts,shift_target;
    uint8_t wake_flags,wake_recovery;
    uint16_t wake_next_start,host_boot_s;
    uint32_t light_center[LIGHT_PROFILE_COUNT];
    uint16_t light_center_mask,light_default_tolerance;
    uint32_t dual_mean_center_half_tenths[LIGHT_PROFILE_COUNT];
    int32_t dual_difference_center_tenths[LIGHT_PROFILE_COUNT];
    uint16_t dual_light_center_mask;
    uint32_t dual_mean_tolerance_half_tenths[LIGHT_PROFILE_COUNT];
    uint32_t dual_difference_tolerance_tenths[LIGHT_PROFILE_COUNT];
    uint16_t dual_light_tolerance_mask;
    uint16_t legacy_v10_padding;
    uint16_t photocell_center_mask;
    uint16_t photocell_tolerance_mask;
    uint16_t photocell_adc_center[LIGHT_PROFILE_COUNT];
    uint16_t photocell_adc_tolerance[LIGHT_PROFILE_COUNT];
    uint16_t photocell2_center_mask;
    uint16_t photocell2_tolerance_mask;
    uint16_t photocell2_adc_center[LIGHT_PROFILE_COUNT];
    uint16_t photocell2_adc_tolerance[LIGHT_PROFILE_COUNT];
} LegacyCalibrationPayloadV12;
typedef struct LegacyCalibrationRecordV12 {
    uint32_t magic;uint16_t version,size;uint32_t sequence,crc32;
    LegacyCalibrationPayloadV12 payload;
} LegacyCalibrationRecordV12;
_Static_assert(offsetof(CalibrationPayload,day_bank)==sizeof(LegacyCalibrationPayloadV13),
               "v13 payload must remain the exact v14 prefix");
_Static_assert(offsetof(CalibrationPayload, photocell3_center_mask) ==
               sizeof(LegacyCalibrationPayloadV12),
               "v12 calibration payload must remain an exact v13 prefix");
typedef struct LegacyCalibrationPayloadV11 {
    uint8_t binding[32];
    uint16_t light_mask;
    uint8_t sound_mask,cycle_armed,cycle_count;
    uint32_t light_low[LIGHT_PROFILE_COUNT],light_high[LIGHT_PROFILE_COUNT];
    uint16_t sound_threshold[SOUND_PROFILE_COUNT],sound_minimum[SOUND_PROFILE_COUNT];
    uint16_t sound_silence[SOUND_PROFILE_COUNT],sound_peak[SOUND_PROFILE_COUNT];
    uint8_t shift_attempts,shift_target;
    uint8_t wake_flags,wake_recovery;
    uint16_t wake_next_start,host_boot_s;
    uint32_t light_center[LIGHT_PROFILE_COUNT];
    uint16_t light_center_mask,light_default_tolerance;
    uint32_t dual_mean_center_half_tenths[LIGHT_PROFILE_COUNT];
    int32_t dual_difference_center_tenths[LIGHT_PROFILE_COUNT];
    uint16_t dual_light_center_mask;
    uint32_t dual_mean_tolerance_half_tenths[LIGHT_PROFILE_COUNT];
    uint32_t dual_difference_tolerance_tenths[LIGHT_PROFILE_COUNT];
    uint16_t dual_light_tolerance_mask;
    uint16_t legacy_v10_padding;
    uint16_t photocell_center_mask;
    uint16_t photocell_tolerance_mask;
    uint16_t photocell_adc_center[LIGHT_PROFILE_COUNT];
    uint16_t photocell_adc_tolerance[LIGHT_PROFILE_COUNT];
} LegacyCalibrationPayloadV11;
typedef struct LegacyCalibrationRecordV11 {
    uint32_t magic;uint16_t version,size;uint32_t sequence,crc32;
    LegacyCalibrationPayloadV11 payload;
} LegacyCalibrationRecordV11;
_Static_assert(offsetof(CalibrationPayload, photocell2_center_mask) ==
               sizeof(LegacyCalibrationPayloadV11),
               "v11 calibration payload must remain an exact v12 prefix");
typedef struct LegacyCalibrationPayloadV10 {
    uint8_t binding[32];
    uint16_t light_mask;
    uint8_t sound_mask,cycle_armed,cycle_count;
    uint32_t light_low[LIGHT_PROFILE_COUNT],light_high[LIGHT_PROFILE_COUNT];
    uint16_t sound_threshold[SOUND_PROFILE_COUNT],sound_minimum[SOUND_PROFILE_COUNT];
    uint16_t sound_silence[SOUND_PROFILE_COUNT],sound_peak[SOUND_PROFILE_COUNT];
    uint8_t shift_attempts,shift_target;
    uint8_t wake_flags,wake_recovery;
    uint16_t wake_next_start,host_boot_s;
    uint32_t light_center[LIGHT_PROFILE_COUNT];
    uint16_t light_center_mask,light_default_tolerance;
    uint32_t dual_mean_center_half_tenths[LIGHT_PROFILE_COUNT];
    int32_t dual_difference_center_tenths[LIGHT_PROFILE_COUNT];
    uint16_t dual_light_center_mask;
    uint32_t dual_mean_tolerance_half_tenths[LIGHT_PROFILE_COUNT];
    uint32_t dual_difference_tolerance_tenths[LIGHT_PROFILE_COUNT];
    uint16_t dual_light_tolerance_mask;
} LegacyCalibrationPayloadV10;
typedef struct LegacyCalibrationRecordV10 {
    uint32_t magic;uint16_t version,size;uint32_t sequence,crc32;
    LegacyCalibrationPayloadV10 payload;
} LegacyCalibrationRecordV10;
typedef struct LegacyCalibrationPayloadV8 {
    uint8_t binding[32];
    uint16_t light_mask;
    uint8_t sound_mask,cycle_armed,cycle_count;
    uint32_t light_low[LIGHT_PROFILE_COUNT],light_high[LIGHT_PROFILE_COUNT];
    uint16_t sound_threshold[SOUND_PROFILE_COUNT],sound_minimum[SOUND_PROFILE_COUNT];
    uint16_t sound_silence[SOUND_PROFILE_COUNT],sound_peak[SOUND_PROFILE_COUNT];
    uint8_t shift_attempts,shift_target;
    uint8_t wake_flags,wake_recovery;
    uint16_t wake_next_start;
    uint16_t host_boot_s;
    uint32_t light_center[LIGHT_PROFILE_COUNT];
    uint16_t light_center_mask,light_default_tolerance;
} LegacyCalibrationPayloadV8;
typedef struct LegacyCalibrationRecordV8 {
    uint32_t magic;uint16_t version,size;uint32_t sequence,crc32;
    LegacyCalibrationPayloadV8 payload;
} LegacyCalibrationRecordV8;
typedef struct LegacyCalibrationPayloadV9 {
    uint8_t binding[32];
    uint16_t light_mask;
    uint8_t sound_mask,cycle_armed,cycle_count;
    uint32_t light_low[LIGHT_PROFILE_COUNT],light_high[LIGHT_PROFILE_COUNT];
    uint16_t sound_threshold[SOUND_PROFILE_COUNT],sound_minimum[SOUND_PROFILE_COUNT];
    uint16_t sound_silence[SOUND_PROFILE_COUNT],sound_peak[SOUND_PROFILE_COUNT];
    uint8_t shift_attempts,shift_target;
    uint8_t wake_flags,wake_recovery;
    uint16_t wake_next_start;
    uint16_t host_boot_s;
    uint32_t light_center[LIGHT_PROFILE_COUNT];
    uint16_t light_center_mask,light_default_tolerance;
    uint32_t dual_mean_center_half_tenths[LIGHT_PROFILE_COUNT];
    int32_t dual_difference_center_tenths[LIGHT_PROFILE_COUNT];
    uint16_t dual_light_center_mask;
} LegacyCalibrationPayloadV9;
typedef struct LegacyCalibrationRecordV9 {
    uint32_t magic;uint16_t version,size;uint32_t sequence,crc32;
    LegacyCalibrationPayloadV9 payload;
} LegacyCalibrationRecordV9;
_Static_assert(offsetof(CalibrationPayload, dual_mean_center_half_tenths) ==
               sizeof(LegacyCalibrationPayloadV8),
               "v8 calibration payload must remain an exact prefix");
_Static_assert(offsetof(CalibrationPayload, dual_mean_tolerance_half_tenths) ==
               sizeof(LegacyCalibrationPayloadV9),
               "v9 calibration payload must remain an exact prefix");
_Static_assert(offsetof(CalibrationPayload, photocell_center_mask) ==
               sizeof(LegacyCalibrationPayloadV10),
               "v10 calibration payload must remain an exact prefix");
typedef struct LegacyCalibrationPayloadV5 {
    uint8_t binding[32];
    uint16_t light_mask;
    uint8_t sound_mask,cycle_armed,cycle_count;
    uint32_t light_low[LIGHT_PROFILE_COUNT],light_high[LIGHT_PROFILE_COUNT];
    uint16_t sound_threshold[SOUND_PROFILE_COUNT],sound_minimum[SOUND_PROFILE_COUNT];
    uint16_t sound_silence[SOUND_PROFILE_COUNT],sound_peak[SOUND_PROFILE_COUNT];
    uint8_t shift_attempts,shift_target;
} LegacyCalibrationPayloadV5;
typedef struct LegacyCalibrationRecordV5 {
    uint32_t magic;uint16_t version,size;uint32_t sequence,crc32;
    LegacyCalibrationPayloadV5 payload;
} LegacyCalibrationRecordV5;
typedef struct LegacyCalibrationRecordV4 {
    uint32_t magic;uint16_t version,size;uint32_t sequence,crc32;
    LegacyCalibrationPayloadV4 payload;
} LegacyCalibrationRecordV4;

typedef struct CalibrationRecord {
    uint32_t magic;
    uint16_t version;
    uint16_t size;
    uint32_t sequence;
    uint32_t crc32;
    CalibrationPayload payload;
} CalibrationRecord;
/* v6 is the record the learned cold start was added to.  Its shape is spelled out
 * rather than inferred so the migration below copies the named prefix it shares
 * with v7 and never reinterprets whatever happened to sit in the padding. */
typedef struct LegacyCalibrationPayloadV6 {
    uint8_t binding[32];
    uint16_t light_mask;
    uint8_t sound_mask,cycle_armed,cycle_count;
    uint32_t light_low[LIGHT_PROFILE_COUNT],light_high[LIGHT_PROFILE_COUNT];
    uint16_t sound_threshold[SOUND_PROFILE_COUNT],sound_minimum[SOUND_PROFILE_COUNT];
    uint16_t sound_silence[SOUND_PROFILE_COUNT],sound_peak[SOUND_PROFILE_COUNT];
    uint8_t shift_attempts,shift_target;
    uint8_t wake_flags;
    uint8_t wake_recovery;
    uint16_t wake_next_start;
} LegacyCalibrationPayloadV6;
typedef struct LegacyCalibrationRecordV6 {
    uint32_t magic;uint16_t version,size;uint32_t sequence,crc32;
    LegacyCalibrationPayloadV6 payload;
} LegacyCalibrationRecordV6;
_Static_assert(sizeof(LegacyCalibrationPayloadV7)==sizeof(LegacyCalibrationPayloadV6),
               "the learned cold start must reuse the v6 trailing padding");

typedef struct LegacyCalibrationPayloadV2 {
    uint8_t binding[32];
    uint8_t light_mask,sound_mask,cycle_armed,cycle_count;
    uint32_t light_low[7],light_high[7];
    uint16_t sound_threshold[2],sound_minimum[2],sound_silence[2],sound_peak[2];
} LegacyCalibrationPayloadV2;
typedef struct LegacyCalibrationRecordV2 {
    uint32_t magic;
    uint16_t version,size;
    uint32_t sequence,crc32;
    LegacyCalibrationPayloadV2 payload;
} LegacyCalibrationRecordV2;
typedef struct LegacyCalibrationPayloadV3 {
    uint8_t binding[32];
    uint8_t light_mask,sound_mask,cycle_armed,cycle_count;
    uint32_t light_low[8],light_high[8];
    uint16_t sound_threshold[3],sound_minimum[3],sound_silence[3],sound_peak[3];
} LegacyCalibrationPayloadV3;
typedef struct LegacyCalibrationRecordV3 {
    uint32_t magic;
    uint16_t version,size;
    uint32_t sequence,crc32;
    LegacyCalibrationPayloadV3 payload;
} LegacyCalibrationRecordV3;

_Static_assert(sizeof(CalibrationRecord) <= CAL_SLOT_SIZE,
               "calibration record fits one A/B flash sector");
static CalibrationRecord current;
static uint32_t active_offset;
static ShiftKind active_calibration_shift=SHIFT_GLOBAL;
static OpticalEpoch calibration_bank_epoch;
bool calibration_store_bank_epoch(uint32_t *out) {
    return optical_epoch_get(&calibration_bank_epoch,out);
}

#define CAL_BANK_FIELDS(X) \
    X(light_mask) X(light_low) X(light_high) X(light_center) \
    X(light_center_mask) X(light_default_tolerance) \
    X(dual_mean_center_half_tenths) X(dual_difference_center_tenths) \
    X(dual_light_center_mask) X(dual_mean_tolerance_half_tenths) \
    X(dual_difference_tolerance_tenths) X(dual_light_tolerance_mask) \
    X(legacy_v10_padding) X(photocell_center_mask) X(photocell_tolerance_mask) \
    X(photocell_adc_center) X(photocell_adc_tolerance) \
    X(photocell2_center_mask) X(photocell2_tolerance_mask) \
    X(photocell2_adc_center) X(photocell2_adc_tolerance) \
    X(photocell3_center_mask) X(photocell3_tolerance_mask) \
    X(photocell3_adc_center) X(photocell3_adc_tolerance)

static void calibration_bank_capture(ShiftCalibrationBank *bank) {
    if(!bank)return;
#define COPY_TO_BANK(field) memcpy(&bank->field,&current.payload.field,sizeof(bank->field));
    CAL_BANK_FIELDS(COPY_TO_BANK)
#undef COPY_TO_BANK
}
static void calibration_bank_restore(const ShiftCalibrationBank *bank) {
    if(!bank)return;
#define COPY_FROM_BANK(field) memcpy(&current.payload.field,&bank->field,sizeof(bank->field));
    CAL_BANK_FIELDS(COPY_FROM_BANK)
#undef COPY_FROM_BANK
}
static void calibration_bank_save_active(void) {
    if(active_calibration_shift==SHIFT_DAY)
        calibration_bank_capture(&current.payload.day_bank);
    else if(active_calibration_shift==SHIFT_NIGHT)
        calibration_bank_capture(&current.payload.night_bank);
}
bool calibration_store_select_shift(ShiftKind shift) {
    if(shift!=SHIFT_DAY&&shift!=SHIFT_NIGHT) {
        if(active_calibration_shift!=SHIFT_GLOBAL)
            optical_epoch_advance(&calibration_bank_epoch);
        calibration_bank_save_active();
        active_calibration_shift=SHIFT_GLOBAL;
        return false;
    }
    if(shift==active_calibration_shift)return true;
    optical_epoch_advance(&calibration_bank_epoch);
    calibration_bank_save_active();
    calibration_bank_restore(shift==SHIFT_DAY
        ?&current.payload.day_bank:&current.payload.night_bank);
    active_calibration_shift=shift;
    return true;
}
ShiftKind calibration_store_selected_shift(void) {
    return active_calibration_shift;
}
static void calibration_bank_seed_day(void) {
    calibration_bank_capture(&current.payload.day_bank);
}

static uint32_t crc32_bytes(const uint8_t *data, size_t size) {
    uint32_t crc=0xffffffffu;
    while(size--){crc^=*data++;for(uint8_t i=0;i<8u;++i)crc=(crc>>1)^(0xedb88320u & (uint32_t)-(int32_t)(crc&1u));}
    return crc^0xffffffffu;
}
static uint32_t record_crc(const CalibrationRecord *record) {
    uint8_t bytes[sizeof(record->sequence)+sizeof(record->payload)];
    memcpy(bytes,&record->sequence,sizeof(record->sequence));
    memcpy(bytes+sizeof(record->sequence),&record->payload,sizeof(record->payload));
    return crc32_bytes(bytes,sizeof(bytes));
}
static uint32_t legacy_record_crc(const LegacyCalibrationRecordV2 *record) {
    uint8_t bytes[sizeof(record->sequence)+sizeof(record->payload)];
    memcpy(bytes,&record->sequence,sizeof(record->sequence));
    memcpy(bytes+sizeof(record->sequence),&record->payload,sizeof(record->payload));
    return crc32_bytes(bytes,sizeof(bytes));
}
static uint32_t legacy_v3_record_crc(const LegacyCalibrationRecordV3 *record) {
    uint8_t bytes[sizeof(record->sequence)+sizeof(record->payload)];
    memcpy(bytes,&record->sequence,sizeof(record->sequence));
    memcpy(bytes+sizeof(record->sequence),&record->payload,sizeof(record->payload));
    return crc32_bytes(bytes,sizeof(bytes));
}
static bool legacy_v4_record_valid(const LegacyCalibrationRecordV4 *r,const uint8_t binding[32]) {
    if(r->magic!=CAL_MAGIC||r->version!=4u||r->size!=sizeof(r->payload)||memcmp(r->payload.binding,binding,32u))return false;
    uint8_t bytes[sizeof(r->sequence)+sizeof(r->payload)];
    memcpy(bytes,&r->sequence,sizeof(r->sequence));memcpy(bytes+sizeof(r->sequence),&r->payload,sizeof(r->payload));
    return r->crc32==crc32_bytes(bytes,sizeof(bytes));
}
static bool legacy_v5_record_valid(const LegacyCalibrationRecordV5 *r,const uint8_t binding[32]) {
    if(r->magic!=CAL_MAGIC||r->version!=5u||r->size!=sizeof(r->payload)||memcmp(r->payload.binding,binding,32u))return false;
    uint8_t bytes[sizeof(r->sequence)+sizeof(r->payload)];
    memcpy(bytes,&r->sequence,sizeof(r->sequence));memcpy(bytes+sizeof(r->sequence),&r->payload,sizeof(r->payload));
    return r->crc32==crc32_bytes(bytes,sizeof(bytes));
}
static bool legacy_v6_record_valid(const LegacyCalibrationRecordV6 *r,const uint8_t binding[32]) {
    if(r->magic!=CAL_MAGIC||r->version!=6u||r->size!=sizeof(r->payload)||memcmp(r->payload.binding,binding,32u))return false;
    uint8_t bytes[sizeof(r->sequence)+sizeof(r->payload)];
    memcpy(bytes,&r->sequence,sizeof(r->sequence));memcpy(bytes+sizeof(r->sequence),&r->payload,sizeof(r->payload));
    return r->crc32==crc32_bytes(bytes,sizeof(bytes));
}
static bool legacy_v7_record_valid(const LegacyCalibrationRecordV7 *r,const uint8_t binding[32]) {
    if(r->magic!=CAL_MAGIC||r->version!=7u||r->size!=sizeof(r->payload)||memcmp(r->payload.binding,binding,32u))return false;
    uint8_t bytes[sizeof(r->sequence)+sizeof(r->payload)];
    memcpy(bytes,&r->sequence,sizeof(r->sequence));memcpy(bytes+sizeof(r->sequence),&r->payload,sizeof(r->payload));
    return r->crc32==crc32_bytes(bytes,sizeof(bytes));
}
static bool legacy_v8_record_valid(const LegacyCalibrationRecordV8 *r,const uint8_t binding[32]) {
    if(r->magic!=CAL_MAGIC||r->version!=8u||r->size!=sizeof(r->payload)||memcmp(r->payload.binding,binding,32u))return false;
    uint8_t bytes[sizeof(r->sequence)+sizeof(r->payload)];
    memcpy(bytes,&r->sequence,sizeof(r->sequence));memcpy(bytes+sizeof(r->sequence),&r->payload,sizeof(r->payload));
    return r->crc32==crc32_bytes(bytes,sizeof(bytes));
}
static bool legacy_v9_record_valid(const LegacyCalibrationRecordV9 *r,const uint8_t binding[32]) {
    if(r->magic!=CAL_MAGIC||r->version!=9u||r->size!=sizeof(r->payload)||memcmp(r->payload.binding,binding,32u))return false;
    uint8_t bytes[sizeof(r->sequence)+sizeof(r->payload)];
    memcpy(bytes,&r->sequence,sizeof(r->sequence));memcpy(bytes+sizeof(r->sequence),&r->payload,sizeof(r->payload));
    return r->crc32==crc32_bytes(bytes,sizeof(bytes));
}
static bool legacy_v11_record_valid(const LegacyCalibrationRecordV11 *r,
                                    const uint8_t binding[32]) {
    if(r->magic!=CAL_MAGIC||r->version!=11u||
       r->size!=sizeof(r->payload)||
       memcmp(r->payload.binding,binding,32u))return false;
    uint8_t bytes[sizeof(r->sequence)+sizeof(r->payload)];
    memcpy(bytes,&r->sequence,sizeof(r->sequence));
    memcpy(bytes+sizeof(r->sequence),&r->payload,sizeof(r->payload));
    return r->crc32==crc32_bytes(bytes,sizeof(bytes));
}
static bool legacy_v12_record_valid(const LegacyCalibrationRecordV12 *r,
                                    const uint8_t binding[32]) {
    if(r->magic!=CAL_MAGIC||r->version!=12u||
       r->size!=sizeof(r->payload)||
       memcmp(r->payload.binding,binding,32u))return false;
    uint8_t bytes[sizeof(r->sequence)+sizeof(r->payload)];
    memcpy(bytes,&r->sequence,sizeof(r->sequence));
    memcpy(bytes+sizeof(r->sequence),&r->payload,sizeof(r->payload));
    return r->crc32==crc32_bytes(bytes,sizeof(bytes));
}
static bool legacy_v13_record_valid(const LegacyCalibrationRecordV13 *r,
                                    const uint8_t binding[32]) {
    if(r->magic!=CAL_MAGIC||r->version!=13u||r->size!=sizeof(r->payload)||
       memcmp(r->payload.binding,binding,32u))return false;
    uint8_t bytes[sizeof(r->sequence)+sizeof(r->payload)];
    memcpy(bytes,&r->sequence,sizeof(r->sequence));
    memcpy(bytes+sizeof(r->sequence),&r->payload,sizeof(r->payload));
    return r->crc32==crc32_bytes(bytes,sizeof(bytes));
}
static bool legacy_v14_record_valid(const LegacyCalibrationRecordV14 *r,
                                    const uint8_t binding[32]) {
    if(r->magic!=CAL_MAGIC||r->version!=14u||r->size!=sizeof(r->payload)||
       memcmp(r->payload.binding,binding,32u))return false;
    uint8_t bytes[sizeof(r->sequence)+sizeof(r->payload)];
    memcpy(bytes,&r->sequence,sizeof(r->sequence));
    memcpy(bytes+sizeof(r->sequence),&r->payload,sizeof(r->payload));
    return r->crc32==crc32_bytes(bytes,sizeof(bytes));
}
static bool legacy_v10_record_valid(const LegacyCalibrationRecordV10 *r,const uint8_t binding[32]) {
    if(r->magic!=CAL_MAGIC||r->version!=10u||r->size!=sizeof(r->payload)||memcmp(r->payload.binding,binding,32u))return false;
    uint8_t bytes[sizeof(r->sequence)+sizeof(r->payload)];
    memcpy(bytes,&r->sequence,sizeof(r->sequence));
    memcpy(bytes+sizeof(r->sequence),&r->payload,sizeof(r->payload));
    return r->crc32==crc32_bytes(bytes,sizeof(bytes));
}
static bool record_valid(const CalibrationRecord *record, const uint8_t binding[32]) {
    if(record->magic!=CAL_MAGIC||record->version!=CAL_VERSION||
       record->size!=sizeof(CalibrationPayload)||memcmp(record->payload.binding,binding,32u))return false;
    return record->crc32==record_crc(record);
}
static bool legacy_record_valid(const LegacyCalibrationRecordV2 *record,
                                const uint8_t binding[32]) {
    if(record->magic!=CAL_MAGIC||record->version!=2u||
       record->size!=sizeof(LegacyCalibrationPayloadV2)||
       memcmp(record->payload.binding,binding,32u))return false;
    return record->crc32==legacy_record_crc(record);
}
static bool legacy_v3_record_valid(const LegacyCalibrationRecordV3 *record,
                                   const uint8_t binding[32]) {
    if(record->magic!=CAL_MAGIC||record->version!=3u||
       record->size!=sizeof(LegacyCalibrationPayloadV3)||
       memcmp(record->payload.binding,binding,32u))return false;
    return record->crc32==legacy_v3_record_crc(record);
}
static const CalibrationRecord *flash_record(uint32_t offset) {
    return (const CalibrationRecord *)(uintptr_t)(XIP_BASE + offset);
}
static uint8_t initialized_program_binding[32];
static bool initialized_program_binding_valid;
bool calibration_store_program_binding(uint8_t out[32]) {
    if (!out || !initialized_program_binding_valid) return false;
    memcpy(out, initialized_program_binding, sizeof(initialized_program_binding));
    return true;
}
void calibration_store_init(const AbvmVm *vm) {
    initialized_program_binding_valid = false;
    memset(initialized_program_binding, 0, sizeof(initialized_program_binding));
    if (vm) {
        memcpy(initialized_program_binding, vm->header.program_sha256,
               sizeof(initialized_program_binding));
        for (size_t i = 0; i < sizeof(initialized_program_binding); ++i)
            if (initialized_program_binding[i]) initialized_program_binding_valid = true;
    }
    optical_epoch_advance(&calibration_bank_epoch);
    uint8_t binding[32]={0};
    if(vm)memcpy(binding,vm->header.program_sha256,sizeof(binding));
    active_calibration_shift=SHIFT_DAY; /* legacy-safe default until GP0 settles */
    const CalibrationRecord *a=flash_record(CAL_OFFSET_A),*b=flash_record(CAL_OFFSET_B);
    bool av=record_valid(a,binding),bv=record_valid(b,binding);
    memset(&current,0,sizeof(current));
    if(av&&(!bv||(int32_t)(a->sequence-b->sequence)>0)){memcpy(&current,a,sizeof(current));active_offset=CAL_OFFSET_A;calibration_bank_restore(&current.payload.day_bank);}
    else if(bv){memcpy(&current,b,sizeof(current));active_offset=CAL_OFFSET_B;calibration_bank_restore(&current.payload.day_bank);}
    else {
        const LegacyCalibrationRecordV14 *v14a=(const LegacyCalibrationRecordV14 *)a;
        const LegacyCalibrationRecordV14 *v14b=(const LegacyCalibrationRecordV14 *)b;
        bool v14av=legacy_v14_record_valid(v14a,binding);
        bool v14bv=legacy_v14_record_valid(v14b,binding);
        const LegacyCalibrationRecordV14 *v14=NULL;
        if(v14av&&(!v14bv||(int32_t)(v14a->sequence-v14b->sequence)>0)){
            v14=v14a;active_offset=CAL_OFFSET_A;
        } else if(v14bv){v14=v14b;active_offset=CAL_OFFSET_B;}
        if(v14){
            current.magic=CAL_MAGIC;current.version=CAL_VERSION;
            current.size=sizeof(CalibrationPayload);current.sequence=v14->sequence;
            memcpy(&current.payload,&v14->payload,sizeof(v14->payload));
            calibration_bank_restore(&current.payload.day_bank);
            return;
        }
        const LegacyCalibrationRecordV13 *v13a=(const LegacyCalibrationRecordV13 *)a;
        const LegacyCalibrationRecordV13 *v13b=(const LegacyCalibrationRecordV13 *)b;
        bool v13av=legacy_v13_record_valid(v13a,binding),v13bv=legacy_v13_record_valid(v13b,binding);
        const LegacyCalibrationRecordV13 *v13=NULL;
        if(v13av&&(!v13bv||(int32_t)(v13a->sequence-v13b->sequence)>0)){v13=v13a;active_offset=CAL_OFFSET_A;}
        else if(v13bv){v13=v13b;active_offset=CAL_OFFSET_B;}
        if(v13){
            current.magic=CAL_MAGIC;current.version=CAL_VERSION;
            current.size=sizeof(CalibrationPayload);current.sequence=v13->sequence;
            memcpy(&current.payload,&v13->payload,sizeof(v13->payload));
            calibration_bank_seed_day();
            return;
        }
        const LegacyCalibrationRecordV12 *v12a=(const LegacyCalibrationRecordV12 *)a;
        const LegacyCalibrationRecordV12 *v12b=(const LegacyCalibrationRecordV12 *)b;
        bool v12av=legacy_v12_record_valid(v12a,binding);
        bool v12bv=legacy_v12_record_valid(v12b,binding);
        const LegacyCalibrationRecordV12 *v12=NULL;
        if(v12av&&(!v12bv||(int32_t)(v12a->sequence-v12b->sequence)>0)){
            v12=v12a;active_offset=CAL_OFFSET_A;
        } else if(v12bv){v12=v12b;active_offset=CAL_OFFSET_B;}
        if(v12){
            current.magic=CAL_MAGIC;current.version=CAL_VERSION;
            current.size=sizeof(CalibrationPayload);
            current.sequence=v12->sequence;
            memcpy(&current.payload,&v12->payload,sizeof(v12->payload));
            calibration_bank_seed_day();
            return;
        }
        const LegacyCalibrationRecordV11 *v11a=(const LegacyCalibrationRecordV11 *)a;
        const LegacyCalibrationRecordV11 *v11b=(const LegacyCalibrationRecordV11 *)b;
        bool v11av=legacy_v11_record_valid(v11a,binding);
        bool v11bv=legacy_v11_record_valid(v11b,binding);
        const LegacyCalibrationRecordV11 *v11=NULL;
        if(v11av&&(!v11bv||(int32_t)(v11a->sequence-v11b->sequence)>0)){
            v11=v11a;active_offset=CAL_OFFSET_A;
        } else if(v11bv){v11=v11b;active_offset=CAL_OFFSET_B;}
        if(v11){
            current.magic=CAL_MAGIC;current.version=CAL_VERSION;
            current.size=sizeof(CalibrationPayload);
            current.sequence=v11->sequence;
            memcpy(&current.payload,&v11->payload,sizeof(v11->payload));
            calibration_bank_seed_day();
            return;
        }
        const LegacyCalibrationRecordV10 *v10a=(const LegacyCalibrationRecordV10 *)a;
        const LegacyCalibrationRecordV10 *v10b=(const LegacyCalibrationRecordV10 *)b;
        bool v10av=legacy_v10_record_valid(v10a,binding);
        bool v10bv=legacy_v10_record_valid(v10b,binding);
        const LegacyCalibrationRecordV10 *v10=NULL;
        if(v10av&&(!v10bv||(int32_t)(v10a->sequence-v10b->sequence)>0)){
            v10=v10a;active_offset=CAL_OFFSET_A;
        } else if(v10bv){v10=v10b;active_offset=CAL_OFFSET_B;}
        if(v10){
            current.magic=CAL_MAGIC;current.version=CAL_VERSION;
            current.size=sizeof(CalibrationPayload);
            current.sequence=v10->sequence;
            memcpy(&current.payload,&v10->payload,sizeof(v10->payload));
            calibration_bank_seed_day();
            return;
        }
        const LegacyCalibrationRecordV9 *v9a=(const LegacyCalibrationRecordV9 *)a,*v9b=(const LegacyCalibrationRecordV9 *)b;
        bool v9av=legacy_v9_record_valid(v9a,binding),v9bv=legacy_v9_record_valid(v9b,binding);
        const LegacyCalibrationRecordV9 *v9=NULL;
        if(v9av&&(!v9bv||(int32_t)(v9a->sequence-v9b->sequence)>0)){v9=v9a;active_offset=CAL_OFFSET_A;}
        else if(v9bv){v9=v9b;active_offset=CAL_OFFSET_B;}
        if(v9){
            current.magic=CAL_MAGIC;current.version=CAL_VERSION;current.size=sizeof(CalibrationPayload);
            current.sequence=v9->sequence;
            memcpy(&current.payload,&v9->payload,sizeof(v9->payload));
            /* v9 stored paired centers but had no mutable tolerance fields. Keep
             * those centers and fall back to the matching descriptor tolerances. */
            current.payload.dual_light_tolerance_mask=0u;
            calibration_bank_seed_day();
            return;
        }
        const LegacyCalibrationRecordV8 *v8a=(const LegacyCalibrationRecordV8 *)a,*v8b=(const LegacyCalibrationRecordV8 *)b;
        bool v8av=legacy_v8_record_valid(v8a,binding),v8bv=legacy_v8_record_valid(v8b,binding);
        const LegacyCalibrationRecordV8 *v8=NULL;
        if(v8av&&(!v8bv||(int32_t)(v8a->sequence-v8b->sequence)>0)){v8=v8a;active_offset=CAL_OFFSET_A;}
        else if(v8bv){v8=v8b;active_offset=CAL_OFFSET_B;}
        if(v8){
            current.magic=CAL_MAGIC;current.version=CAL_VERSION;current.size=sizeof(CalibrationPayload);
            current.sequence=v8->sequence;
            memcpy(&current.payload,&v8->payload,sizeof(v8->payload));
            calibration_bank_seed_day();
            return;
        }
        const LegacyCalibrationRecordV7 *v7a=(const LegacyCalibrationRecordV7 *)a,*v7b=(const LegacyCalibrationRecordV7 *)b;
        bool v7av=legacy_v7_record_valid(v7a,binding),v7bv=legacy_v7_record_valid(v7b,binding);
        const LegacyCalibrationRecordV7 *v7=NULL;
        if(v7av&&(!v7bv||(int32_t)(v7a->sequence-v7b->sequence)>0)){v7=v7a;active_offset=CAL_OFFSET_A;}
        else if(v7bv){v7=v7b;active_offset=CAL_OFFSET_B;}
        if(v7){
            current.magic=CAL_MAGIC;current.version=CAL_VERSION;current.size=sizeof(CalibrationPayload);
            current.sequence=v7->sequence;
            memcpy(&current.payload,&v7->payload,sizeof(v7->payload));
            calibration_bank_seed_day();
            return;
        }
        const LegacyCalibrationRecordV6 *v6a=(const LegacyCalibrationRecordV6 *)a,*v6b=(const LegacyCalibrationRecordV6 *)b;
        bool v6av=legacy_v6_record_valid(v6a,binding),v6bv=legacy_v6_record_valid(v6b,binding);
        const LegacyCalibrationRecordV6 *v6=NULL;
        if(v6av&&(!v6bv||(int32_t)(v6a->sequence-v6b->sequence)>0)){v6=v6a;active_offset=CAL_OFFSET_A;}
        else if(v6bv){v6=v6b;active_offset=CAL_OFFSET_B;}
        if(v6){
            current.magic=CAL_MAGIC;current.version=CAL_VERSION;current.size=sizeof(CalibrationPayload);
            current.sequence=v6->sequence;
            /* Copy the fields v6 and v7 share, and start the new one empty: a
             * record written before the field existed has no cold start in it, and
             * reading the padding it used to carry would invent one. */
            memcpy(&current.payload,&v6->payload,offsetof(CalibrationPayload,host_boot_s));
            current.payload.host_boot_s=0u;
            calibration_bank_seed_day();
            return;
        }
        const LegacyCalibrationRecordV5 *v5a=(const LegacyCalibrationRecordV5 *)a,*v5b=(const LegacyCalibrationRecordV5 *)b;
        bool v5av=legacy_v5_record_valid(v5a,binding),v5bv=legacy_v5_record_valid(v5b,binding);
        const LegacyCalibrationRecordV5 *v5=NULL;
        if(v5av&&(!v5bv||(int32_t)(v5a->sequence-v5b->sequence)>0)){v5=v5a;active_offset=CAL_OFFSET_A;}
        else if(v5bv){v5=v5b;active_offset=CAL_OFFSET_B;}
        if(v5){
            current.magic=CAL_MAGIC;current.version=CAL_VERSION;current.size=sizeof(CalibrationPayload);
            current.sequence=v5->sequence;
            /* Wake fields follow v5's trailing padding; copy named common bytes
             * only, so the migrated record starts with no wake history. */
            memcpy(&current.payload,&v5->payload,offsetof(CalibrationPayload,wake_flags));
            calibration_bank_seed_day();
            return;
        }
        const LegacyCalibrationRecordV4 *v4a=(const LegacyCalibrationRecordV4 *)a,*v4b=(const LegacyCalibrationRecordV4 *)b;
        bool v4av=legacy_v4_record_valid(v4a,binding),v4bv=legacy_v4_record_valid(v4b,binding);
        const LegacyCalibrationRecordV4 *v4=NULL;
        if(v4av&&(!v4bv||(int32_t)(v4a->sequence-v4b->sequence)>0)){v4=v4a;active_offset=CAL_OFFSET_A;}
        else if(v4bv){v4=v4b;active_offset=CAL_OFFSET_B;}
        if(v4){
            current.magic=CAL_MAGIC;current.version=CAL_VERSION;current.size=sizeof(CalibrationPayload);
            current.sequence=v4->sequence;
            /* New fields follow v4's trailing padding; copy named common bytes only. */
            memcpy(&current.payload,&v4->payload,offsetof(CalibrationPayload,shift_attempts));
            current.payload.shift_attempts=0u;current.payload.shift_target=0u;
            calibration_bank_seed_day();return;
        }
        const LegacyCalibrationRecordV3 *v3a=(const LegacyCalibrationRecordV3 *)a;
        const LegacyCalibrationRecordV3 *v3b=(const LegacyCalibrationRecordV3 *)b;
        bool v3av=legacy_v3_record_valid(v3a,binding);
        bool v3bv=legacy_v3_record_valid(v3b,binding);
        const LegacyCalibrationRecordV3 *legacy_v3=NULL;
        if(v3av&&(!v3bv||(int32_t)(v3a->sequence-v3b->sequence)>0)){
            legacy_v3=v3a;active_offset=CAL_OFFSET_A;
        } else if(v3bv){legacy_v3=v3b;active_offset=CAL_OFFSET_B;}
        const LegacyCalibrationRecordV2 *la=(const LegacyCalibrationRecordV2 *)a;
        const LegacyCalibrationRecordV2 *lb=(const LegacyCalibrationRecordV2 *)b;
        bool lav=!legacy_v3&&legacy_record_valid(la,binding);
        bool lbv=!legacy_v3&&legacy_record_valid(lb,binding);
        const LegacyCalibrationRecordV2 *legacy=NULL;
        if(lav&&(!lbv||(int32_t)(la->sequence-lb->sequence)>0)){legacy=la;active_offset=CAL_OFFSET_A;}
        else if(lbv){legacy=lb;active_offset=CAL_OFFSET_B;}
        else active_offset=CAL_OFFSET_B;
        current.magic=CAL_MAGIC;current.version=CAL_VERSION;
        current.size=sizeof(CalibrationPayload);memcpy(current.payload.binding,binding,32u);
        if(legacy_v3){
            current.sequence=legacy_v3->sequence;
            current.payload.light_mask=legacy_v3->payload.light_mask;
            current.payload.sound_mask=legacy_v3->payload.sound_mask;
            current.payload.cycle_armed=legacy_v3->payload.cycle_armed;
            current.payload.cycle_count=legacy_v3->payload.cycle_count;
            memcpy(current.payload.light_low,legacy_v3->payload.light_low,
                   sizeof(legacy_v3->payload.light_low));
            memcpy(current.payload.light_high,legacy_v3->payload.light_high,
                   sizeof(legacy_v3->payload.light_high));
            memcpy(current.payload.sound_threshold,legacy_v3->payload.sound_threshold,
                   sizeof(legacy_v3->payload.sound_threshold));
            memcpy(current.payload.sound_minimum,legacy_v3->payload.sound_minimum,
                   sizeof(legacy_v3->payload.sound_minimum));
            memcpy(current.payload.sound_silence,legacy_v3->payload.sound_silence,
                   sizeof(legacy_v3->payload.sound_silence));
            memcpy(current.payload.sound_peak,legacy_v3->payload.sound_peak,
                   sizeof(legacy_v3->payload.sound_peak));
        } else if(legacy){
            current.sequence=legacy->sequence;
            current.payload.light_mask=legacy->payload.light_mask;
            current.payload.sound_mask=legacy->payload.sound_mask;
            current.payload.cycle_armed=legacy->payload.cycle_armed;
            current.payload.cycle_count=legacy->payload.cycle_count;
            memcpy(current.payload.light_low,legacy->payload.light_low,
                   sizeof(legacy->payload.light_low));
            memcpy(current.payload.light_high,legacy->payload.light_high,
                   sizeof(legacy->payload.light_high));
            memcpy(current.payload.sound_threshold,legacy->payload.sound_threshold,
                   sizeof(legacy->payload.sound_threshold));
            memcpy(current.payload.sound_minimum,legacy->payload.sound_minimum,
                   sizeof(legacy->payload.sound_minimum));
            memcpy(current.payload.sound_silence,legacy->payload.sound_silence,
                   sizeof(legacy->payload.sound_silence));
            memcpy(current.payload.sound_peak,legacy->payload.sound_peak,
                   sizeof(legacy->payload.sound_peak));
        }
        calibration_bank_seed_day();
    }
}
static bool persist(void) {
    calibration_bank_save_active();
    uint32_t target=active_offset==CAL_OFFSET_A?CAL_OFFSET_B:CAL_OFFSET_A;
    static uint8_t page[CAL_SLOT_SIZE] __attribute__((aligned(4)));
    ++current.sequence;
    current.crc32=record_crc(&current);
    memset(page,0xff,CAL_SLOT_SIZE);memcpy(page,&current,sizeof(current));
    uint32_t irq=save_and_disable_interrupts();
    flash_range_erase(target,CAL_SLOT_SIZE);
    flash_range_program(target,page,CAL_SLOT_SIZE);
    restore_interrupts(irq);
    const CalibrationRecord *written=flash_record(target);
    if(!record_valid(written,current.payload.binding)||written->sequence!=current.sequence)return false;
    active_offset=target;return true;
}
bool calibration_store_light_get(uint8_t id,uint32_t *low,uint32_t *high){
    if(id<1u||id>LIGHT_PROFILE_COUNT||!(current.payload.light_mask&(1u<<(id-1u)))||!low||!high)return false;
    *low=current.payload.light_low[id-1u];*high=current.payload.light_high[id-1u];return true;
}
bool calibration_store_light_set(uint8_t id,uint32_t low,uint32_t high){
    if(id<1u||id>LIGHT_PROFILE_COUNT||low>high||high>1000000u)return false;
    uint32_t lows[LIGHT_PROFILE_COUNT],highs[LIGHT_PROFILE_COUNT];
    memcpy(lows,current.payload.light_low,sizeof(lows));
    memcpy(highs,current.payload.light_high,sizeof(highs));
    lows[id-1u]=low;highs[id-1u]=high;
    return calibration_store_light_update((uint16_t)(1u<<(id-1u)),lows,highs);
}
bool calibration_store_light_update(uint16_t update_mask,const uint32_t lows[9],
                                    const uint32_t highs[9]){
    if(!update_mask||!lows||!highs)return false;
    for(uint8_t i=0;i<LIGHT_PROFILE_COUNT;++i)
        if((update_mask&(1u<<i))&&(lows[i]>highs[i]||highs[i]>1000000u))
            return false;
    CalibrationRecord before=current;
    uint32_t before_offset=active_offset;
    for(uint8_t i=0;i<LIGHT_PROFILE_COUNT;++i)if(update_mask&(1u<<i)){
        current.payload.light_low[i]=lows[i];
        current.payload.light_high[i]=highs[i];
    }
    current.payload.light_mask|=update_mask;
    current.payload.light_center_mask&=(uint16_t)~update_mask;
    if(persist())return true;
    current=before;active_offset=before_offset;return false;
}
uint16_t calibration_store_light_tolerance(void){
    return current.payload.light_default_tolerance ? current.payload.light_default_tolerance : 10u;
}
bool calibration_store_light_center(uint8_t id,uint32_t *center){
    if(id<1u||id>9u||!center||!(current.payload.light_center_mask&(1u<<(id-1u))))return false;
    *center=current.payload.light_center[id-1u];return true;
}
/* One A/B transaction for tolerance, centres and selected profile ranges. */
bool calibration_store_light_sync(uint16_t mask,const uint32_t lows[9],const uint32_t highs[9],
                                  const uint32_t centers[9],uint16_t tolerance){
    if(!mask||(mask&~0x1ffu)||!lows||!highs||!centers||tolerance<1u||tolerance>10000u)return false;
    for(uint8_t i=0;i<9u;i++)if(mask&(1u<<i))
        if(lows[i]>centers[i]||centers[i]>highs[i]||highs[i]>1000000u)return false;
    CalibrationRecord before=current;uint32_t before_offset=active_offset;
    for(uint8_t i=0;i<9u;i++)if(mask&(1u<<i)){
        current.payload.light_low[i]=lows[i];current.payload.light_high[i]=highs[i];
        current.payload.light_center[i]=centers[i];
    }
    current.payload.light_mask|=mask;current.payload.light_center_mask|=mask;
    current.payload.light_default_tolerance=tolerance;
    if(persist())return true;
    current=before;active_offset=before_offset;return false;
}
bool calibration_store_dual_light_get(uint8_t id,uint32_t *mean_center,
                                      int32_t *difference_center){
    if(id<1u||id>LIGHT_PROFILE_COUNT||!mean_center||!difference_center||
       !(current.payload.dual_light_center_mask&(1u<<(id-1u))))return false;
    *mean_center=current.payload.dual_mean_center_half_tenths[id-1u];
    *difference_center=current.payload.dual_difference_center_tenths[id-1u];
    return true;
}
CalibrationCenterStatus calibration_store_dual_center_status(
    uint8_t id,uint32_t *mean,int32_t *difference){
    if(id<1u||id>LIGHT_PROFILE_COUNT||!mean||!difference)
        return CAL_CENTER_BAD_ARGUMENT;
    if(!(current.payload.dual_light_center_mask&(uint16_t)(1u<<(id-1u))))
        return CAL_CENTER_ABSENT;
    uint32_t m=current.payload.dual_mean_center_half_tenths[id-1u];
    int32_t d=current.payload.dual_difference_center_tenths[id-1u];
    if(m>20000000u||d < -10000000||d>10000000)return CAL_CENTER_INVALID;
    *mean=m;*difference=d;return CAL_CENTER_VALID;
}
CalibrationCenterStatus calibration_store_photocell_center_status(
    uint8_t id,uint8_t channel,uint16_t *center){
    if(id<1u||id>LIGHT_PROFILE_COUNT||channel<1u||channel>3u||!center)
        return CAL_CENTER_BAD_ARGUMENT;
    uint16_t mask;const uint16_t *values;
    switch(channel){
    case 1u: mask=current.payload.photocell_center_mask;
        values=current.payload.photocell_adc_center;break;
    case 2u: mask=current.payload.photocell2_center_mask;
        values=current.payload.photocell2_adc_center;break;
    default: mask=current.payload.photocell3_center_mask;
        values=current.payload.photocell3_adc_center;break;
    }
    if(!(mask&(uint16_t)(1u<<(id-1u))))return CAL_CENTER_ABSENT;
    uint16_t value=values[id-1u];
    if(value>4095u)return CAL_CENTER_INVALID;
    *center=value;return CAL_CENTER_VALID;
}
CalibrationToleranceStatus calibration_store_dual_tolerance_status(
    uint8_t id,uint32_t *mean_tolerance,uint32_t *difference_tolerance){
    if(id<1u||id>LIGHT_PROFILE_COUNT||!mean_tolerance||!difference_tolerance)
        return CAL_TOLERANCE_BAD_ARGUMENT;
    uint16_t bit=(uint16_t)(1u<<(id-1u));
    if(!(current.payload.dual_light_tolerance_mask&bit))return CAL_TOLERANCE_ABSENT;
    uint32_t m=current.payload.dual_mean_tolerance_half_tenths[id-1u];
    uint32_t d=current.payload.dual_difference_tolerance_tenths[id-1u];
    if(!m||m>20000000u||!d||d>10000000u)return CAL_TOLERANCE_INVALID;
    *mean_tolerance=m;*difference_tolerance=d;
    return CAL_TOLERANCE_VALID;
}
CalibrationToleranceStatus calibration_store_photocell_tolerance_status(
    uint8_t id,uint8_t channel,uint16_t *tolerance){
    if(id<1u||id>LIGHT_PROFILE_COUNT||channel<1u||channel>3u||!tolerance)
        return CAL_TOLERANCE_BAD_ARGUMENT;
    uint16_t mask;const uint16_t *values;
    switch(channel){
    case 1u: mask=current.payload.photocell_tolerance_mask;
        values=current.payload.photocell_adc_tolerance;break;
    case 2u: mask=current.payload.photocell2_tolerance_mask;
        values=current.payload.photocell2_adc_tolerance;break;
    default: mask=current.payload.photocell3_tolerance_mask;
        values=current.payload.photocell3_adc_tolerance;break;
    }
    if(!(mask&(uint16_t)(1u<<(id-1u))))return CAL_TOLERANCE_ABSENT;
    uint16_t value=values[id-1u];
    if(!value||value>4095u)return CAL_TOLERANCE_INVALID;
    *tolerance=value;return CAL_TOLERANCE_VALID;
}
bool calibration_store_dual_light_tolerance_get(
    uint8_t id,uint32_t *mean_tolerance,uint32_t *difference_tolerance){
    if(id<1u||id>LIGHT_PROFILE_COUNT||!mean_tolerance||!difference_tolerance||
       !(current.payload.dual_light_tolerance_mask&(1u<<(id-1u))))return false;
    *mean_tolerance=current.payload.dual_mean_tolerance_half_tenths[id-1u];
    *difference_tolerance=current.payload.dual_difference_tolerance_tenths[id-1u];
    return *mean_tolerance>0u&&*mean_tolerance<=20000000u&&
           *difference_tolerance>0u&&*difference_tolerance<=10000000u;
}
static bool dual_light_sync_internal(uint16_t mask,const uint32_t means[9],
    const uint32_t mean_tolerances[9],const int32_t differences[9],
    const uint32_t difference_tolerances[9],
    const uint16_t photocell_tolerances[9]){
    if(!mask||(mask&~0x1ffu)||!means||!mean_tolerances||!differences||
       !difference_tolerances)return false;
    for(uint8_t i=0;i<LIGHT_PROFILE_COUNT;++i)if(mask&(1u<<i))
        if(means[i]>20000000u||differences[i]<-10000000||
           differences[i]>10000000||!mean_tolerances[i]||
           mean_tolerances[i]>20000000u||!difference_tolerances[i]||
           difference_tolerances[i]>10000000u)return false;
    if(photocell_tolerances)
        for(uint8_t i=0;i<LIGHT_PROFILE_COUNT;++i)if(mask&(1u<<i))
            if(!photocell_tolerances[i]||photocell_tolerances[i]>4095u)
                return false;
    CalibrationRecord before=current;uint32_t before_offset=active_offset;
    for(uint8_t i=0;i<LIGHT_PROFILE_COUNT;++i)if(mask&(1u<<i)){
        current.payload.dual_mean_center_half_tenths[i]=means[i];
        current.payload.dual_mean_tolerance_half_tenths[i]=mean_tolerances[i];
        current.payload.dual_difference_center_tenths[i]=differences[i];
        current.payload.dual_difference_tolerance_tenths[i]=difference_tolerances[i];
        if(photocell_tolerances){
            current.payload.photocell_adc_tolerance[i]=photocell_tolerances[i];
            current.payload.photocell_tolerance_mask|=(uint16_t)(1u<<i);
        }
    }
    current.payload.dual_light_center_mask|=mask;
    current.payload.dual_light_tolerance_mask|=mask;
    if(persist())return true;
    current=before;active_offset=before_offset;return false;
}
bool calibration_store_dual_light_sync(uint16_t mask,const uint32_t means[9],
    const uint32_t mean_tolerances[9],const int32_t differences[9],
    const uint32_t difference_tolerances[9]){
    return dual_light_sync_internal(mask,means,mean_tolerances,differences,
                                    difference_tolerances,NULL);
}
bool calibration_store_dual_light_experiment_sync(uint16_t mask,
    const uint32_t means[9],const uint32_t mean_tolerances[9],
    const int32_t differences[9],const uint32_t difference_tolerances[9],
    const uint16_t photocell_tolerances[9]){
    return dual_light_sync_internal(mask,means,mean_tolerances,differences,
                                    difference_tolerances,
                                    photocell_tolerances);
}
bool calibration_store_photocell_center_get(uint8_t id,uint16_t *center){
    if(id<1u||id>LIGHT_PROFILE_COUNT||!center||
       !(current.payload.photocell_center_mask&(1u<<(id-1u))))return false;
    *center=current.payload.photocell_adc_center[id-1u];
    return *center<=4095u;
}
bool calibration_store_photocell_tolerance_get(uint8_t id,uint16_t *tolerance){
    if(id<1u||id>LIGHT_PROFILE_COUNT||!tolerance||
       !(current.payload.photocell_tolerance_mask&(1u<<(id-1u))))return false;
    *tolerance=current.payload.photocell_adc_tolerance[id-1u];
    return *tolerance>0u&&*tolerance<=4095u;
}
bool calibration_store_photocell_sync(uint16_t mask,const uint16_t centers[9],
                                      const uint16_t tolerances[9]){
    if(!mask||(mask&~0x1ffu)||!centers||!tolerances)return false;
    for(uint8_t i=0u;i<LIGHT_PROFILE_COUNT;++i)if(mask&(1u<<i))
        if(centers[i]>4095u||!tolerances[i]||tolerances[i]>4095u)return false;
    CalibrationRecord before=current;uint32_t before_offset=active_offset;
    for(uint8_t i=0u;i<LIGHT_PROFILE_COUNT;++i)if(mask&(1u<<i)){
        current.payload.photocell_adc_center[i]=centers[i];
        current.payload.photocell_adc_tolerance[i]=tolerances[i];
    }
    current.payload.photocell_center_mask|=mask;
    current.payload.photocell_tolerance_mask|=mask;
    if(persist())return true;
    current=before;active_offset=before_offset;return false;
}
bool calibration_store_photocell2_center_get(uint8_t id,uint16_t *center){
    if(id<1u||id>LIGHT_PROFILE_COUNT||!center||
       !(current.payload.photocell2_center_mask&(1u<<(id-1u))))return false;
    *center=current.payload.photocell2_adc_center[id-1u];
    return *center<=4095u;
}
bool calibration_store_photocell2_tolerance_get(uint8_t id,uint16_t *tolerance){
    if(id<1u||id>LIGHT_PROFILE_COUNT||!tolerance||
       !(current.payload.photocell2_tolerance_mask&(1u<<(id-1u))))return false;
    *tolerance=current.payload.photocell2_adc_tolerance[id-1u];
    return *tolerance>0u&&*tolerance<=4095u;
}
bool calibration_store_photocell3_center_get(uint8_t id,uint16_t *center){
    if(id<1u||id>LIGHT_PROFILE_COUNT||!center||
       !(current.payload.photocell3_center_mask&(1u<<(id-1u))))return false;
    *center=current.payload.photocell3_adc_center[id-1u];
    return *center<=4095u;
}
bool calibration_store_photocell3_tolerance_get(uint8_t id,uint16_t *tolerance){
    if(id<1u||id>LIGHT_PROFILE_COUNT||!tolerance||
       !(current.payload.photocell3_tolerance_mask&(1u<<(id-1u))))return false;
    *tolerance=current.payload.photocell3_adc_tolerance[id-1u];
    return *tolerance>0u&&*tolerance<=4095u;
}
bool calibration_store_photocell_triple_sync(uint16_t mask,
    const uint16_t centers[9],const uint16_t tolerances[9],
    const uint16_t centers2[9],const uint16_t tolerances2[9],
    const uint16_t centers3[9],const uint16_t tolerances3[9]){
    if(!mask||(mask&~0x1ffu)||!centers||!tolerances||!centers2||
       !tolerances2||!centers3||!tolerances3)return false;
    for(uint8_t i=0u;i<LIGHT_PROFILE_COUNT;++i)if(mask&(1u<<i))
        if(centers[i]>4095u||!tolerances[i]||tolerances[i]>4095u||
           centers2[i]>4095u||!tolerances2[i]||tolerances2[i]>4095u||
           centers3[i]>4095u||!tolerances3[i]||tolerances3[i]>4095u)
            return false;
    CalibrationRecord before=current;uint32_t before_offset=active_offset;
    for(uint8_t i=0u;i<LIGHT_PROFILE_COUNT;++i)if(mask&(1u<<i)){
        current.payload.photocell_adc_center[i]=centers[i];
        current.payload.photocell_adc_tolerance[i]=tolerances[i];
        current.payload.photocell2_adc_center[i]=centers2[i];
        current.payload.photocell2_adc_tolerance[i]=tolerances2[i];
        current.payload.photocell3_adc_center[i]=centers3[i];
        current.payload.photocell3_adc_tolerance[i]=tolerances3[i];
    }
    current.payload.photocell_center_mask|=mask;
    current.payload.photocell_tolerance_mask|=mask;
    current.payload.photocell2_center_mask|=mask;
    current.payload.photocell2_tolerance_mask|=mask;
    current.payload.photocell3_center_mask|=mask;
    current.payload.photocell3_tolerance_mask|=mask;
    if(persist())return true;
    current=before;active_offset=before_offset;return false;
}
bool calibration_store_dual_light_triple_sync(uint16_t mask,
    const uint32_t means[9],const uint32_t mean_tolerances[9],
    const int32_t differences[9],const uint32_t difference_tolerances[9],
    const uint16_t centers1[9],const uint16_t tolerances1[9],
    uint16_t calibrated1_mask,const uint16_t centers2[9],
    const uint16_t tolerances2[9],uint16_t calibrated2_mask,
    const uint16_t centers3[9],const uint16_t tolerances3[9],
    uint16_t calibrated3_mask){
    if(!mask||(mask&~0x01ffu)||!means||!mean_tolerances||!differences||
       !difference_tolerances||!centers1||!tolerances1||!centers2||
       !tolerances2||!centers3||!tolerances3||
       (calibrated1_mask&~mask)||(calibrated2_mask&~mask)||
       (calibrated3_mask&~mask))return false;
    for(uint8_t i=0u;i<LIGHT_PROFILE_COUNT;++i)if(mask&(uint16_t)(1u<<i)){
        if(means[i]>20000000u||differences[i]<-10000000||
           differences[i]>10000000||!mean_tolerances[i]||
           mean_tolerances[i]>20000000u||!difference_tolerances[i]||
           difference_tolerances[i]>10000000u||
           centers1[i]>4095u||!tolerances1[i]||tolerances1[i]>4095u||
           centers2[i]>4095u||!tolerances2[i]||tolerances2[i]>4095u||
           centers3[i]>4095u||!tolerances3[i]||tolerances3[i]>4095u)
            return false;
    }
    CalibrationRecord before=current;
    uint32_t before_offset=active_offset;
    for(uint8_t i=0u;i<LIGHT_PROFILE_COUNT;++i)if(mask&(uint16_t)(1u<<i)){
        const uint16_t bit=(uint16_t)(1u<<i);
        current.payload.dual_mean_center_half_tenths[i]=means[i];
        current.payload.dual_mean_tolerance_half_tenths[i]=mean_tolerances[i];
        current.payload.dual_difference_center_tenths[i]=differences[i];
        current.payload.dual_difference_tolerance_tenths[i]=difference_tolerances[i];
        if(calibrated1_mask&bit){
            current.payload.photocell_adc_center[i]=centers1[i];
            current.payload.photocell_center_mask|=bit;
        } else if(!(current.payload.photocell_center_mask&bit))
            current.payload.photocell_adc_center[i]=centers1[i];
        current.payload.photocell_adc_tolerance[i]=tolerances1[i];
        if(calibrated2_mask&bit){
            current.payload.photocell2_adc_center[i]=centers2[i];
            current.payload.photocell2_center_mask|=bit;
        } else if(!(current.payload.photocell2_center_mask&bit))
            current.payload.photocell2_adc_center[i]=centers2[i];
        current.payload.photocell2_adc_tolerance[i]=tolerances2[i];
        if(calibrated3_mask&bit){
            current.payload.photocell3_adc_center[i]=centers3[i];
            current.payload.photocell3_center_mask|=bit;
        } else if(!(current.payload.photocell3_center_mask&bit))
            current.payload.photocell3_adc_center[i]=centers3[i];
        current.payload.photocell3_adc_tolerance[i]=tolerances3[i];
        current.payload.photocell_tolerance_mask|=bit;
        current.payload.photocell2_tolerance_mask|=bit;
        current.payload.photocell3_tolerance_mask|=bit;
    }
    current.payload.dual_light_center_mask|=mask;
    current.payload.dual_light_tolerance_mask|=mask;
    if(persist())return true;
    current=before;active_offset=before_offset;return false;
}
bool calibration_store_photocell_pair_sync(uint16_t mask,
    const uint16_t centers[9],const uint16_t tolerances[9],
    const uint16_t centers2[9],const uint16_t tolerances2[9]){
    if(!mask||(mask&~0x1ffu)||!centers||!tolerances||!centers2||!tolerances2)
        return false;
    for(uint8_t i=0u;i<LIGHT_PROFILE_COUNT;++i)if(mask&(1u<<i))
        if(centers[i]>4095u||!tolerances[i]||tolerances[i]>4095u||
           centers2[i]>4095u||!tolerances2[i]||tolerances2[i]>4095u)
            return false;
    CalibrationRecord before=current;uint32_t before_offset=active_offset;
    for(uint8_t i=0u;i<LIGHT_PROFILE_COUNT;++i)if(mask&(1u<<i)){
        current.payload.photocell_adc_center[i]=centers[i];
        current.payload.photocell_adc_tolerance[i]=tolerances[i];
        current.payload.photocell2_adc_center[i]=centers2[i];
        current.payload.photocell2_adc_tolerance[i]=tolerances2[i];
    }
    current.payload.photocell_center_mask|=mask;
    current.payload.photocell_tolerance_mask|=mask;
    current.payload.photocell2_center_mask|=mask;
    current.payload.photocell2_tolerance_mask|=mask;
    if(persist())return true;
    current=before;active_offset=before_offset;return false;
}
bool calibration_store_photocell_tolerance_sync(
    uint16_t mask,const uint16_t tolerances[9]){
    if(!mask||(mask&~0x1ffu)||!tolerances)return false;
    for(uint8_t i=0u;i<LIGHT_PROFILE_COUNT;++i)if(mask&(1u<<i))
        if(!tolerances[i]||tolerances[i]>4095u)return false;
    CalibrationRecord before=current;uint32_t before_offset=active_offset;
    for(uint8_t i=0u;i<LIGHT_PROFILE_COUNT;++i)if(mask&(1u<<i))
        current.payload.photocell_adc_tolerance[i]=tolerances[i];
    current.payload.photocell_tolerance_mask|=mask;
    if(persist())return true;
    current=before;active_offset=before_offset;return false;
}
bool calibration_store_sound_get(uint16_t id,uint16_t *threshold,uint16_t *minimum){
    if(id<1u||id>SOUND_PROFILE_COUNT||!(current.payload.sound_mask&(1u<<(id-1u)))||!threshold||!minimum)return false;
    *threshold=current.payload.sound_threshold[id-1u];*minimum=current.payload.sound_minimum[id-1u];return true;
}
bool calibration_store_sound_set(uint16_t id,uint16_t threshold,uint16_t minimum,uint16_t silence,uint16_t peak){
    if(id<1u||id>SOUND_PROFILE_COUNT||!threshold||threshold>511u||!minimum||peak<=silence)return false;
    uint8_t i=(uint8_t)(id-1u);current.payload.sound_threshold[i]=threshold;current.payload.sound_minimum[i]=minimum;
    current.payload.sound_silence[i]=silence;current.payload.sound_peak[i]=peak;
    current.payload.sound_mask|=(uint8_t)(1u<<i);return persist();
}
bool calibration_store_cycle_armed(void){return current.payload.cycle_armed==0xa5u;}
uint8_t calibration_store_cycle_count(void){return current.payload.cycle_count;}
bool calibration_store_cycle_arm_next(uint8_t maximum){
    if(!maximum||current.payload.cycle_count>=maximum){
        if(!current.payload.cycle_armed)return false;
        current.payload.cycle_armed=0u;
        (void)persist();
        return false;
    }
    current.payload.cycle_armed=0xa5u;
    ++current.payload.cycle_count;
    return persist();
}
bool calibration_store_cycle_clear_armed(void){
    if(!current.payload.cycle_armed)return true;
    current.payload.cycle_armed=0u;
    return persist();
}
bool calibration_store_cycle_mark_live(void){
    if(current.payload.cycle_armed==0xa5u)return true;
    current.payload.cycle_armed=0xa5u;
    return persist();
}
bool calibration_store_cycle_reset(void){
    if(!current.payload.cycle_armed&&!current.payload.cycle_count)return true;
    current.payload.cycle_armed=0u;
    current.payload.cycle_count=0u;
    return persist();
}
uint32_t calibration_store_revision(void){return current.sequence;}

uint8_t calibration_store_shift_attempts(void){return current.payload.shift_attempts;}
uint8_t calibration_store_shift_target(void){return current.payload.shift_target;}
static bool persist_transaction(CalibrationRecord before,uint32_t offset){
    if(persist())return true;
    current=before;active_offset=offset;return false;
}
bool calibration_store_shift_begin(uint8_t target,uint8_t maximum){
    if((target!=1u&&target!=2u)||!maximum||maximum>10u||current.payload.shift_attempts>=maximum)return false;
    CalibrationRecord before=current;uint32_t offset=active_offset;
    ++current.payload.shift_attempts;current.payload.shift_target=target;current.payload.cycle_armed=0xa5u;
    return persist_transaction(before,offset);
}
bool calibration_store_shift_complete(void){
    if(!current.payload.shift_target)return true;
    CalibrationRecord before=current;uint32_t offset=active_offset;
    current.payload.shift_target=0u;current.payload.shift_attempts=0u;
    current.payload.cycle_count=0u;current.payload.cycle_armed=0u;
    return persist_transaction(before,offset);
}
bool calibration_store_shift_clear(void){
    if(!current.payload.shift_target&&!current.payload.shift_attempts)return true;
    CalibrationRecord before=current;uint32_t offset=active_offset;
    current.payload.shift_target=0u;current.payload.shift_attempts=0u;
    return persist_transaction(before,offset);
}
bool calibration_store_handoff_wait_set(ShiftKind origin){
    if(origin!=SHIFT_GLOBAL&&origin!=SHIFT_DAY&&origin!=SHIFT_NIGHT)return false;
    CalibrationRecord before=current;uint32_t offset=active_offset;
    current.payload.handoff_wait=0xa5u;
    current.payload.handoff_origin=(uint8_t)origin;
    return persist_transaction(before,offset);
}
bool calibration_store_handoff_wait_clear(void){
    if(!current.payload.handoff_wait&&!current.payload.handoff_origin)return true;
    CalibrationRecord before=current;uint32_t offset=active_offset;
    current.payload.handoff_wait=0u;
    current.payload.handoff_origin=(uint8_t)SHIFT_GLOBAL;
    return persist_transaction(before,offset);
}
bool calibration_store_handoff_wait_pending(void){
    /* Any nonzero marker is treated as pending. Unknown encodings fail closed. */
    return current.payload.handoff_wait!=0u;
}
ShiftKind calibration_store_handoff_wait_origin(void){
    if(current.payload.handoff_wait!=0xa5u)return SHIFT_GLOBAL;
    if(current.payload.handoff_origin==SHIFT_DAY)return SHIFT_DAY;
    if(current.payload.handoff_origin==SHIFT_NIGHT)return SHIFT_NIGHT;
    return SHIFT_GLOBAL;
}


/* 0xa6 stores an explicitly selected recovery target, NOT an inferred origin.
 * Only the exact legacy unknown marker is eligible. Unknown/corrupt encodings
 * remain blocked. The transactional update survives power loss. */
bool calibration_store_handoff_wait_unknown(void){
    return current.payload.handoff_wait==0xa5u&&
           current.payload.handoff_origin==(uint8_t)SHIFT_GLOBAL;
}
bool calibration_store_handoff_bind_target(ShiftKind target){
    if(!calibration_store_handoff_wait_unknown()||
       (target!=SHIFT_DAY&&target!=SHIFT_NIGHT))return false;
    CalibrationRecord before=current;uint32_t offset=active_offset;
    current.payload.handoff_wait=0xa6u;
    current.payload.handoff_origin=(uint8_t)target;
    return persist_transaction(before,offset);
}
ShiftKind calibration_store_handoff_bound_target(void){
    if(current.payload.handoff_wait!=0xa6u)return SHIFT_GLOBAL;
    if(current.payload.handoff_origin==SHIFT_DAY)return SHIFT_DAY;
    if(current.payload.handoff_origin==SHIFT_NIGHT)return SHIFT_NIGHT;
    return SHIFT_GLOBAL;
}

static uint8_t wake_flags_of(bool host_asleep,bool pending){
    uint8_t flags=0u;
    if(host_asleep)flags|=1u;
    if(pending)flags|=2u;
    return flags;
}
bool calibration_store_wake_get(WakeStoreState *state){
    if(!state)return false;
    state->host_asleep=(current.payload.wake_flags&1u)!=0u;
    state->pending=(current.payload.wake_flags&2u)!=0u;
    state->recovery_attempts=current.payload.wake_recovery;
    state->next_start=current.payload.wake_next_start;
    state->host_boot_s=current.payload.host_boot_s;
    return true;
}
/* Called from the main loop, so it is deliberately write-free when nothing the
 * recovery decision depends on has changed: a sector erase per loop iteration
 * would wear the slot out in days. */
bool calibration_store_wake_set(const WakeStoreState *state){
    if(!state)return false;
    uint8_t flags=wake_flags_of(state->host_asleep,state->pending);
    if(current.payload.wake_flags==flags&&
       current.payload.wake_recovery==state->recovery_attempts&&
       current.payload.wake_next_start==state->next_start&&
       current.payload.host_boot_s==state->host_boot_s)return true;
    CalibrationRecord before=current;uint32_t offset=active_offset;
    current.payload.wake_flags=flags;
    current.payload.wake_recovery=state->recovery_attempts;
    current.payload.wake_next_start=state->next_start;
    current.payload.host_boot_s=state->host_boot_s;
    return persist_transaction(before,offset);
}
bool calibration_store_wake_recovery_reset(void){
    if(!current.payload.wake_recovery)return true;
    CalibrationRecord before=current;uint32_t offset=active_offset;
    current.payload.wake_recovery=0u;
    return persist_transaction(before,offset);
}
