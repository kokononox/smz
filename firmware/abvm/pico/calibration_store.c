#include "calibration_store.h"
#include <stddef.h>
#include <string.h>
#include "hardware/flash.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"

#define CAL_MAGIC 0x314c4143u
#define CAL_VERSION 12u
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
typedef struct CalibrationPayload {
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
    uint32_t light_center[LIGHT_PROFILE_COUNT];
    uint16_t light_center_mask;
    uint16_t light_default_tolerance; /* 0 = legacy/default 1.0 lux */
    uint32_t dual_mean_center_half_tenths[LIGHT_PROFILE_COUNT];
    int32_t dual_difference_center_tenths[LIGHT_PROFILE_COUNT];
    uint16_t dual_light_center_mask;
    uint32_t dual_mean_tolerance_half_tenths[LIGHT_PROFILE_COUNT];
    uint32_t dual_difference_tolerance_tenths[LIGHT_PROFILE_COUNT];
    uint16_t dual_light_tolerance_mask;
    /* Preserve the tail padding of the v10 payload as part of its prefix. */
    uint16_t legacy_v10_padding;
    uint16_t photocell_center_mask;
    uint16_t photocell_tolerance_mask;
    uint16_t photocell_adc_center[LIGHT_PROFILE_COUNT];
    uint16_t photocell_adc_tolerance[LIGHT_PROFILE_COUNT];
    uint16_t photocell2_center_mask;
    uint16_t photocell2_tolerance_mask;
    uint16_t photocell2_adc_center[LIGHT_PROFILE_COUNT];
    uint16_t photocell2_adc_tolerance[LIGHT_PROFILE_COUNT];
} CalibrationPayload;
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

_Static_assert(sizeof(CalibrationRecord) <= 2u * FLASH_PAGE_SIZE,
               "calibration record fits the two-page write buffer");
/* Optional extension after the unchanged two-page v12 record. Older firmware
 * can still read the base record; if it subsequently writes, the extension is
 * erased and must be treated as uncalibrated, never reconstructed from the
 * legacy ellipse. Current firmware validates both pieces as one A/B unit. */
#define ALPHA_EXT_MAGIC 0x31415849u
#define ALPHA_EXT_VERSION 1u
#define ALPHA_EXT_OFFSET (2u * FLASH_PAGE_SIZE)
typedef struct AlphaCalibrationExtension {
    uint32_t magic, version, sequence, crc32;
    uint16_t mask1, mask2;
    uint32_t center1[LIGHT_PROFILE_COUNT], tolerance1[LIGHT_PROFILE_COUNT];
    uint32_t center2[LIGHT_PROFILE_COUNT], tolerance2[LIGHT_PROFILE_COUNT];
} AlphaCalibrationExtension;
_Static_assert(sizeof(AlphaCalibrationExtension)<=FLASH_PAGE_SIZE,
               "independent sensor extension must fit one page");
_Static_assert(ALPHA_EXT_OFFSET+FLASH_PAGE_SIZE<=CAL_SLOT_SIZE,
               "base and extension must fit one flash sector");
#if defined(ABVM_ALPHA_ANCHOR_STORE_LAB) && ABVM_ALPHA_ANCHOR_STORE_LAB
#if !defined(ABVM_HOST_ONLY_TEST) || !ABVM_HOST_ONLY_TEST
#error "Anchor storage experiment is host-only"
#endif
#define ALPHA_ANCHOR_V2 2u
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
#define ALPHA_ANCHOR_V3 3u
#define ALPHA_ANCHOR_V4 4u
#define ALPHA_ANCHOR_EXT_VERSION 5u
#else
#define ALPHA_ANCHOR_EXT_VERSION ALPHA_ANCHOR_V2
#endif
typedef struct AlphaAnchorExtension {
    AlphaCalibrationExtension base;
    uint16_t anchor_mask1, anchor_mask2;
    uint32_t anchor1[LIGHT_PROFILE_COUNT], anchor2[LIGHT_PROFILE_COUNT];
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
    uint16_t recal_mask;
    uint16_t recovery_mask1, recovery_mask2;
    /* V5: shares the CRC-protected extension, not a second 16-byte record. */
    uint16_t required_mask;
#endif
} AlphaAnchorExtension;
_Static_assert(sizeof(AlphaAnchorExtension)<=FLASH_PAGE_SIZE, "anchor extension fits page");
static AlphaAnchorExtension anchors;
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
/* V2 used the 16 bytes following its 240-byte extension. */
#define ALPHA_RECAL_STATE_OFFSET (ALPHA_EXT_OFFSET + offsetof(AlphaAnchorExtension, recal_mask))
#else
#define ALPHA_RECAL_STATE_OFFSET (ALPHA_EXT_OFFSET + sizeof(AlphaAnchorExtension))
#endif
#else
#define ALPHA_RECAL_STATE_OFFSET (ALPHA_EXT_OFFSET + sizeof(AlphaCalibrationExtension))
#endif
#define ALPHA_RECAL_STATE_MAGIC 0x31525849u
typedef struct AlphaRecalibrationState {
    uint32_t magic;
    uint32_t sequence;
    uint16_t required_mask;
    uint16_t reserved;
    uint32_t crc32;
} AlphaRecalibrationState;
_Static_assert(sizeof(AlphaRecalibrationState)==16u,
               "recalibration state must remain a compact 16-byte record");
_Static_assert(ALPHA_RECAL_STATE_OFFSET+sizeof(AlphaRecalibrationState)<=
               ALPHA_EXT_OFFSET+FLASH_PAGE_SIZE,
               "recalibration state must fit in the existing extension page");
static CalibrationRecord current;
static AlphaCalibrationExtension independent;
static AlphaRecalibrationState recalibration_state;
/* Keep a failed write fail-closed for this boot. It is intentionally separate
 * from the durable copy, so an operator can retry a manual calibration. */
static uint16_t recalibration_ram_mask;
static uint32_t active_offset;

static uint32_t crc32_bytes(const uint8_t *data, size_t size) {
    uint32_t crc=0xffffffffu;
    while(size--){crc^=*data++;for(uint8_t i=0;i<8u;++i)crc=(crc>>1)^(0xedb88320u & (uint32_t)-(int32_t)(crc&1u));}
    return crc^0xffffffffu;
}
#if defined(ABVM_ALPHA_ANCHOR_STORE_LAB) && ABVM_ALPHA_ANCHOR_STORE_LAB
static uint32_t anchor_crc(const AlphaAnchorExtension *ext) {
    AlphaAnchorExtension copy=*ext;
    copy.base.crc32=0u;
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
    size_t bytes=copy.base.version==ALPHA_ANCHOR_V2 ?
        offsetof(AlphaAnchorExtension,recal_mask) :
        (copy.base.version==ALPHA_ANCHOR_V3 ?
         (offsetof(AlphaAnchorExtension,recovery_mask1)+3u)&~3u : sizeof(copy));
    return crc32_bytes((const uint8_t *)&copy,bytes);
#else
    return crc32_bytes((const uint8_t *)&copy,sizeof(copy));
#endif
}
#endif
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
static bool legacy_v10_record_valid(const LegacyCalibrationRecordV10 *r,const uint8_t binding[32]) {
    if(r->magic!=CAL_MAGIC||r->version!=10u||r->size!=sizeof(r->payload)||memcmp(r->payload.binding,binding,32u))return false;
    uint8_t bytes[sizeof(r->sequence)+sizeof(r->payload)];
    memcpy(bytes,&r->sequence,sizeof(r->sequence));
    memcpy(bytes+sizeof(r->sequence),&r->payload,sizeof(r->payload));
    return r->crc32==crc32_bytes(bytes,sizeof(bytes));
}
static uint32_t independent_crc(const AlphaCalibrationExtension *ext) {
    AlphaCalibrationExtension copy=*ext;
    copy.crc32=0u;
    return crc32_bytes((const uint8_t *)&copy,sizeof(copy));
}
static uint32_t recalibration_state_crc(const AlphaRecalibrationState *state) {
    AlphaRecalibrationState copy=*state;
    copy.crc32=0u;
    return crc32_bytes((const uint8_t *)&copy,sizeof(copy));
}
static bool independent_valid_or_absent(const CalibrationRecord *record) {
    const uint8_t *bytes=(const uint8_t *)record+ALPHA_EXT_OFFSET;
    bool erased=true;
    for(size_t i=0;i<FLASH_PAGE_SIZE;i++)if(bytes[i]!=0xffu){erased=false;break;}
    if(erased)return true;
    const AlphaCalibrationExtension *ext=(const AlphaCalibrationExtension *)bytes;
    if(ext->magic!=ALPHA_EXT_MAGIC||ext->sequence!=record->sequence||
       (ext->mask1&~0x1ffu)||(ext->mask2&~0x1ffu))return false;
#if defined(ABVM_ALPHA_ANCHOR_STORE_LAB) && ABVM_ALPHA_ANCHOR_STORE_LAB
    if(ext->version==ALPHA_ANCHOR_EXT_VERSION || ext->version==ALPHA_ANCHOR_V2
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
       || ext->version==ALPHA_ANCHOR_V3 || ext->version==ALPHA_ANCHOR_V4
#endif
    ) {
        const AlphaAnchorExtension *v2=(const AlphaAnchorExtension *)bytes;
        if(v2->base.crc32!=anchor_crc(v2)||(v2->anchor_mask1&~ext->mask1)||
           (v2->anchor_mask2&~ext->mask2))return false;
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
        if(ext->version!=ALPHA_ANCHOR_V2 && (v2->recal_mask&~0x1ffu))return false;
        if((ext->version==ALPHA_ANCHOR_V4 || ext->version==ALPHA_ANCHOR_EXT_VERSION) &&
           (((v2->recovery_mask1|v2->recovery_mask2)&~0x1ffu)||
            (v2->recovery_mask1 & v2->recovery_mask2)))return false;
        if(ext->version==ALPHA_ANCHOR_EXT_VERSION && (v2->required_mask&~0x03ffu))return false;
#endif
        for(uint8_t i=0;i<LIGHT_PROFILE_COUNT;i++) {
            if((v2->anchor_mask1&(1u<<i))&&v2->anchor1[i]>10000000u)return false;
            if((v2->anchor_mask2&(1u<<i))&&v2->anchor2[i]>10000000u)return false;
        }
    } else
#endif
    if(ext->version!=ALPHA_EXT_VERSION||ext->crc32!=independent_crc(ext))return false;
    for(uint8_t i=0;i<LIGHT_PROFILE_COUNT;i++) {
        if((ext->mask1&(1u<<i))&&(!ext->tolerance1[i]||
           ext->tolerance1[i]>10000000u||ext->center1[i]>10000000u))return false;
        if((ext->mask2&(1u<<i))&&(!ext->tolerance2[i]||
           ext->tolerance2[i]>10000000u||ext->center2[i]>10000000u))return false;
    }
    return true;
}
static bool recalibration_state_valid_or_absent(const CalibrationRecord *record) {
    const uint8_t *bytes=(const uint8_t *)record+ALPHA_RECAL_STATE_OFFSET;
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
    const AlphaCalibrationExtension *ext=(const AlphaCalibrationExtension *)((const uint8_t *)record+ALPHA_EXT_OFFSET);
    if(ext->magic!=ALPHA_EXT_MAGIC) return true;
    if(ext->version==ALPHA_ANCHOR_V3 || ext->version==ALPHA_ANCHOR_V4 || ext->version==ALPHA_ANCHOR_EXT_VERSION) return true;
    if(ext->version==ALPHA_EXT_VERSION) bytes=(const uint8_t *)ext+sizeof(AlphaCalibrationExtension);
#endif
    bool erased=true;
    for(size_t i=0;i<sizeof(AlphaRecalibrationState);i++)
        if(bytes[i]!=0xffu){erased=false;break;}
    if(erased)return true;
    const AlphaRecalibrationState *state=(const AlphaRecalibrationState *)bytes;
    return state->magic==ALPHA_RECAL_STATE_MAGIC&&
           state->sequence==record->sequence&&state->reserved==0u&&
           !(state->required_mask&~0x03ffu)&&
           state->crc32==recalibration_state_crc(state);
}
static bool record_valid(const CalibrationRecord *record, const uint8_t binding[32]) {
    if(record->magic!=CAL_MAGIC||record->version!=CAL_VERSION||
       record->size!=sizeof(CalibrationPayload)||memcmp(record->payload.binding,binding,32u))return false;
    return record->crc32==record_crc(record)&&
           independent_valid_or_absent(record)&&
           recalibration_state_valid_or_absent(record);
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
void calibration_store_init(const AbvmVm *vm) {
    uint8_t binding[32]={0};
    if(vm)memcpy(binding,vm->header.program_sha256,sizeof(binding));
    const CalibrationRecord *a=flash_record(CAL_OFFSET_A),*b=flash_record(CAL_OFFSET_B);
    bool av=record_valid(a,binding),bv=record_valid(b,binding);
    memset(&current,0,sizeof(current));
    memset(&independent,0,sizeof(independent));
    memset(&recalibration_state,0,sizeof(recalibration_state));
    recalibration_ram_mask=0u;
#if defined(ABVM_ALPHA_ANCHOR_STORE_LAB) && ABVM_ALPHA_ANCHOR_STORE_LAB
    memset(&anchors,0,sizeof(anchors));
#endif
    if(av&&(!bv||(int32_t)(a->sequence-b->sequence)>0)){memcpy(&current,a,sizeof(current));active_offset=CAL_OFFSET_A;}
    else if(bv){memcpy(&current,b,sizeof(current));active_offset=CAL_OFFSET_B;}
    if(av||bv) {
        const CalibrationRecord *selected=active_offset==CAL_OFFSET_A?a:b;
        const AlphaCalibrationExtension *ext=(const AlphaCalibrationExtension *)
            ((const uint8_t *)selected+ALPHA_EXT_OFFSET);
        if(ext->magic==ALPHA_EXT_MAGIC)memcpy(&independent,ext,sizeof(independent));
        const AlphaRecalibrationState *saved_recalibration=
            (const AlphaRecalibrationState *)((const uint8_t *)selected+ALPHA_RECAL_STATE_OFFSET);
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
        if(ext->magic==ALPHA_EXT_MAGIC && ext->version==ALPHA_ANCHOR_EXT_VERSION) {
            const AlphaAnchorExtension *v5=(const AlphaAnchorExtension *)ext;
            recalibration_state.required_mask=v5->required_mask;
        } else if(ext->magic==ALPHA_EXT_MAGIC && ext->version==ALPHA_EXT_VERSION) {
            saved_recalibration=(const AlphaRecalibrationState *)((const uint8_t *)ext+sizeof(AlphaCalibrationExtension));
            if(saved_recalibration->magic==ALPHA_RECAL_STATE_MAGIC) memcpy(&recalibration_state,saved_recalibration,sizeof(recalibration_state));
        } else if(ext->magic==ALPHA_EXT_MAGIC && ext->version==ALPHA_ANCHOR_V2 && saved_recalibration->magic==ALPHA_RECAL_STATE_MAGIC) {
            memcpy(&recalibration_state,saved_recalibration,sizeof(recalibration_state));
        }
#else
        if(saved_recalibration->magic==ALPHA_RECAL_STATE_MAGIC)
            memcpy(&recalibration_state,saved_recalibration,sizeof(recalibration_state));
#endif
        recalibration_ram_mask=recalibration_state.required_mask;
#if defined(ABVM_ALPHA_ANCHOR_STORE_LAB) && ABVM_ALPHA_ANCHOR_STORE_LAB
        if(ext->magic==ALPHA_EXT_MAGIC && (ext->version==ALPHA_ANCHOR_EXT_VERSION || ext->version==ALPHA_ANCHOR_V2
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
           || ext->version==ALPHA_ANCHOR_V3 || ext->version==ALPHA_ANCHOR_V4
#endif
        )) {
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
            size_t size=ext->version==ALPHA_ANCHOR_V2 ? offsetof(AlphaAnchorExtension,recal_mask) :
                (ext->version==ALPHA_ANCHOR_V3 ? offsetof(AlphaAnchorExtension,recovery_mask1) :
                 (ext->version==ALPHA_ANCHOR_V4 ? offsetof(AlphaAnchorExtension,required_mask) : sizeof(anchors)));
            memcpy(&anchors,ext,size);
#else
            memcpy(&anchors,ext,sizeof(anchors));
#endif
        }
#endif
        return;
    }
    else {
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
            current.payload.shift_attempts=0u;current.payload.shift_target=0u;return;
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
    }
}
static bool persist(void) {
    uint32_t target=active_offset==CAL_OFFSET_A?CAL_OFFSET_B:CAL_OFFSET_A;
    uint8_t page[3u * FLASH_PAGE_SIZE];
    ++current.sequence;
    current.crc32=record_crc(&current);
    independent.magic=ALPHA_EXT_MAGIC;independent.version=ALPHA_EXT_VERSION;
    independent.sequence=current.sequence;independent.crc32=independent_crc(&independent);
    recalibration_state.magic=ALPHA_RECAL_STATE_MAGIC;
    recalibration_state.sequence=current.sequence;
    recalibration_state.reserved=0u;
    recalibration_state.crc32=recalibration_state_crc(&recalibration_state);
    memset(page,0xff,sizeof(page));memcpy(page,&current,sizeof(current));
#if defined(ABVM_ALPHA_ANCHOR_STORE_LAB) && ABVM_ALPHA_ANCHOR_STORE_LAB
    AlphaAnchorExtension next=anchors;
    next.base=independent;next.base.version=ALPHA_ANCHOR_EXT_VERSION;
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
    next.required_mask=recalibration_state.required_mask;
#endif
    next.base.crc32=anchor_crc(&next);
    memcpy(page+ALPHA_EXT_OFFSET,&next,sizeof(next));
#else
    memcpy(page+ALPHA_EXT_OFFSET,&independent,sizeof(independent));
#endif
#if !defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) || !ABVM_ALPHA_PERSISTENT_RECAL_LAB
    memcpy(page+ALPHA_RECAL_STATE_OFFSET,&recalibration_state,sizeof(recalibration_state));
#endif
    uint32_t irq=save_and_disable_interrupts();
    flash_range_erase(target,CAL_SLOT_SIZE);
    /* Commit the extension first. If power fails before or while writing the
     * base, the base CRC is invalid and the older A/B slot wins. Writing base
     * first could leave a valid base with an absent extension after power loss. */
    flash_range_program(target+ALPHA_EXT_OFFSET,page+ALPHA_EXT_OFFSET,FLASH_PAGE_SIZE);
    flash_range_program(target,page,ALPHA_EXT_OFFSET);
    restore_interrupts(irq);
    const CalibrationRecord *written=flash_record(target);
    if(!record_valid(written,current.payload.binding)||written->sequence!=current.sequence)return false;
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
    /* Legacy records may legitimately lack an extension, but a newly written
     * transaction must contain exactly the extension we attempted to write.
     * This check is host-only and does not solve reboot fallback after a cut. */
    if(memcmp((const uint8_t *)written+ALPHA_EXT_OFFSET,
              page+ALPHA_EXT_OFFSET,FLASH_PAGE_SIZE)!=0)return false;
#endif
    active_offset=target;return true;
}
bool calibration_store_independent_get(uint8_t id,bool second,
                                       uint32_t *center,uint32_t *tolerance) {
    if(id<1u||id>LIGHT_PROFILE_COUNT||!center||!tolerance)return false;
    uint8_t i=(uint8_t)(id-1u);uint16_t mask=second?independent.mask2:independent.mask1;
    if(!(mask&(1u<<i)))return false;
    *center=second?independent.center2[i]:independent.center1[i];
    *tolerance=second?independent.tolerance2[i]:independent.tolerance1[i];
    return true;
}
bool calibration_store_independent_sync(uint16_t mask1,uint16_t mask2,
        const uint32_t center1[9],const uint32_t tolerance1[9],
        const uint32_t center2[9],const uint32_t tolerance2[9]) {
    if(!(mask1|mask2)||((mask1|mask2)&~0x1ffu)||
       (mask1&&(!center1||!tolerance1))||(mask2&&(!center2||!tolerance2)))return false;
    for(uint8_t i=0;i<LIGHT_PROFILE_COUNT;i++) {
        if((mask1&(1u<<i))&&(center1[i]>10000000u||!tolerance1[i]||tolerance1[i]>10000000u))return false;
        if((mask2&(1u<<i))&&(center2[i]>10000000u||!tolerance2[i]||tolerance2[i]>10000000u))return false;
    }
    CalibrationRecord before=current;AlphaCalibrationExtension saved=independent;
    uint32_t offset=active_offset;
    for(uint8_t i=0;i<LIGHT_PROFILE_COUNT;i++) {
        if(mask1&(1u<<i)){independent.center1[i]=center1[i];independent.tolerance1[i]=tolerance1[i];}
        if(mask2&(1u<<i)){independent.center2[i]=center2[i];independent.tolerance2[i]=tolerance2[i];}
    }
    independent.mask1|=mask1;independent.mask2|=mask2;
    if(persist())return true;
    current=before;independent=saved;active_offset=offset;return false;
}
#if defined(ABVM_ALPHA_ANCHOR_STORE_LAB) && ABVM_ALPHA_ANCHOR_STORE_LAB
/* Only a validated manual measurement may call this transactional API. */
bool alpha_anchor_store_manual(uint8_t id,uint32_t c1,uint32_t t1,uint32_t c2,uint32_t t2) {
    if(id<1u||id>LIGHT_PROFILE_COUNT||c1>10000000u||c2>10000000u||
       !t1||!t2||t1>10000000u||t2>10000000u)return false;
    CalibrationRecord old=current;AlphaCalibrationExtension old_independent=independent;
    AlphaAnchorExtension old_anchors=anchors;uint32_t offset=active_offset;
    uint8_t i=(uint8_t)(id-1u);uint16_t bit=(uint16_t)(1u<<i);
    independent.center1[i]=c1;independent.center2[i]=c2;
    independent.tolerance1[i]=t1;independent.tolerance2[i]=t2;
    independent.mask1|=bit;independent.mask2|=bit;
    anchors.anchor1[i]=c1;anchors.anchor2[i]=c2;
    anchors.anchor_mask1|=bit;anchors.anchor_mask2|=bit;
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
    anchors.recal_mask &= (uint16_t)~bit;
    anchors.recovery_mask1 &= (uint16_t)~bit;
    anchors.recovery_mask2 &= (uint16_t)~bit;
#endif
    if(persist())return true;
    current=old;independent=old_independent;anchors=old_anchors;active_offset=offset;
    return false;
}
#if defined(ABVM_ALPHA_PERSISTENT_RECAL_LAB) && ABVM_ALPHA_PERSISTENT_RECAL_LAB
uint16_t alpha_anchor_recal_mask(void) { return anchors.recal_mask; }
uint16_t alpha_anchor_recovery_mask(void) {
    return (uint16_t)(anchors.recovery_mask1|anchors.recovery_mask2);
}
bool alpha_anchor_recovery_begin(uint8_t id,bool second) {
    if(id<1u||id>LIGHT_PROFILE_COUNT)return false;
    uint16_t bit=(uint16_t)(1u<<(id-1u));
    if((anchors.recal_mask|alpha_anchor_recovery_mask())&bit)return false;
    if(!((second?anchors.anchor_mask2:anchors.anchor_mask1)&bit))return false;
    CalibrationRecord old=current;AlphaCalibrationExtension old_independent=independent;
    AlphaAnchorExtension old_anchors=anchors;uint32_t offset=active_offset;
    if(second)anchors.recovery_mask2|=bit;else anchors.recovery_mask1|=bit;
    if(persist())return true;
    current=old;independent=old_independent;anchors=old_anchors;active_offset=offset;
    return false;
}
bool alpha_anchor_recovery_abort(uint8_t id,bool second) {
    if(id<1u||id>LIGHT_PROFILE_COUNT)return false;
    uint16_t bit=(uint16_t)(1u<<(id-1u));
    if(!((second?anchors.recovery_mask2:anchors.recovery_mask1)&bit))return false;
    CalibrationRecord old=current;AlphaCalibrationExtension old_independent=independent;
    AlphaAnchorExtension old_anchors=anchors;uint32_t offset=active_offset;
    if(second)anchors.recovery_mask2 &= (uint16_t)~bit;
    else anchors.recovery_mask1 &= (uint16_t)~bit;
    if(persist())return true;
    current=old;independent=old_independent;anchors=old_anchors;active_offset=offset;
    return false;
}
bool alpha_anchor_recovery_commit(uint8_t id,bool second,uint32_t center) {
    if(id<1u||id>LIGHT_PROFILE_COUNT||center>10000000u)return false;
    uint8_t i=(uint8_t)(id-1u);uint16_t bit=(uint16_t)(1u<<i);
    if((anchors.recal_mask&bit)||
       !((second?anchors.recovery_mask2:anchors.recovery_mask1)&bit)||
       !((second?anchors.anchor_mask2:anchors.anchor_mask1)&bit)||
       !((second?independent.mask2:independent.mask1)&bit))return false;
    uint32_t origin=second?anchors.anchor2[i]:anchors.anchor1[i];
    if((center>origin?center-origin:origin-center)>100u)return false;
    CalibrationRecord old=current;AlphaCalibrationExtension old_independent=independent;
    AlphaAnchorExtension old_anchors=anchors;uint32_t offset=active_offset;
    if(second){independent.center2[i]=center;anchors.recovery_mask2 &= (uint16_t)~bit;}
    else {independent.center1[i]=center;anchors.recovery_mask1 &= (uint16_t)~bit;}
    if(persist())return true;
    current=old;independent=old_independent;anchors=old_anchors;active_offset=offset;
    return false;
}
bool alpha_anchor_recovery_save(uint8_t id,bool second,uint32_t center) {
    if(id<1u||id>LIGHT_PROFILE_COUNT||center>10000000u)return false;
    uint8_t i=(uint8_t)(id-1u);uint16_t bit=(uint16_t)(1u<<i);
    uint16_t anchor_mask=second?anchors.anchor_mask2:anchors.anchor_mask1;
    uint16_t calibration_mask=second?independent.mask2:independent.mask1;
    uint16_t recovery_mask=second?anchors.recovery_mask2:anchors.recovery_mask1;
    if((anchors.recal_mask&bit)||(recovery_mask&bit)||!(anchor_mask&bit)||
       !(calibration_mask&bit))return false;
    uint32_t origin=second?anchors.anchor2[i]:anchors.anchor1[i];
    if((center>origin?center-origin:origin-center)>100u)return false;
    CalibrationRecord old=current;AlphaCalibrationExtension old_independent=independent;
    AlphaAnchorExtension old_anchors=anchors;uint32_t offset=active_offset;
    if(second)independent.center2[i]=center;
    else independent.center1[i]=center;
    if(persist())return true;
    current=old;independent=old_independent;anchors=old_anchors;active_offset=offset;
    return false;
}
bool alpha_anchor_recal_require(uint8_t id) {
    if(id<1u||id>LIGHT_PROFILE_COUNT)return false;
    uint16_t bit=(uint16_t)(1u<<(id-1u));
    if(anchors.recal_mask&bit)return true;
    CalibrationRecord old=current;AlphaCalibrationExtension old_independent=independent;
    AlphaAnchorExtension old_anchors=anchors;uint32_t offset=active_offset;
    anchors.recal_mask|=bit;
    if(persist())return true;
    current=old;independent=old_independent;anchors=old_anchors;active_offset=offset;
    return false;
}
#endif
bool alpha_anchor_store_get(uint8_t id,bool second,uint32_t *anchor) {
    if(!anchor||id<1u||id>LIGHT_PROFILE_COUNT)return false;
    unsigned i=id-1u;uint16_t mask=second?anchors.anchor_mask2:anchors.anchor_mask1;
    if(!(mask&(1u<<i)))return false;
    *anchor=second?anchors.anchor2[i]:anchors.anchor1[i];return true;
}
#endif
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
    AlphaCalibrationExtension independent_before=independent;
    AlphaRecalibrationState recalibration_before=recalibration_state;
    if(persist())return true;
    current=before;independent=independent_before;
    recalibration_state=recalibration_before;active_offset=offset;
    return false;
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
uint16_t calibration_store_recal_required_mask(void) {
    return (uint16_t)(recalibration_state.required_mask|recalibration_ram_mask);
}
bool calibration_store_recal_required_mark(uint8_t profile_id) {
    uint16_t bit=(profile_id>=1u&&profile_id<=LIGHT_PROFILE_COUNT)
        ?(uint16_t)(1u<<(profile_id-1u))
        :(uint16_t)(1u<<9u);
    recalibration_ram_mask|=bit;
    if(recalibration_state.required_mask&bit)return true;
    CalibrationRecord old_current=current;
    AlphaCalibrationExtension old_independent=independent;
    AlphaRecalibrationState old_state=recalibration_state;
    uint32_t old_offset=active_offset;
    recalibration_state.required_mask|=bit;
    if(persist())return true;
    current=old_current;
    independent=old_independent;
    recalibration_state=old_state;
    active_offset=old_offset;
    /* Do not roll back the RAM interlock on a failed flash write. */
    return false;
}
bool calibration_store_recal_required_clear(uint8_t profile_id) {
    if(profile_id<1u||profile_id>LIGHT_PROFILE_COUNT)return false;
    uint16_t clear=(uint16_t)((1u<<(profile_id-1u))|(1u<<9u));
    uint16_t old_ram_mask=recalibration_ram_mask;
    recalibration_ram_mask&=(uint16_t)~clear;
    if(!(recalibration_state.required_mask&clear))return true;
    CalibrationRecord old_current=current;
    AlphaCalibrationExtension old_independent=independent;
    AlphaRecalibrationState old_state=recalibration_state;
    uint32_t old_offset=active_offset;
    recalibration_state.required_mask&=(uint16_t)~clear;
    if(persist())return true;
    current=old_current;
    independent=old_independent;
    recalibration_state=old_state;
    active_offset=old_offset;
    recalibration_ram_mask=old_ram_mask;
    return false;
}
