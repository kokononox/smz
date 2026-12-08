#include "abvm_vm.h"
#include "guard_runtime.h"
#include "light_sensor.h"
#include "optical_return_window.h"

#include <stdio.h>
#include <stdlib.h>

static LightSensorSnapshot light_pair = {
    .primary_valid = true,
    .secondary_present = true,
    .secondary_valid = true,
    .primary_lux_tenths = 10000u,
    .primary_age_ms = 0u,
    .secondary_lux_tenths = 10000u,
    .secondary_age_ms = 0u,
};
static uint16_t photocell_adc[3] = {500u, 500u, 500u};
static uint32_t photocell_sample_at[3] = {1000u, 1000u, 1000u};
static bool photocell_valid[3] = {true, true, true};

bool light_sensor_latest(uint32_t *lux_tenths, uint32_t *age_ms,
                         uint32_t now) {
    (void)lux_tenths;
    (void)age_ms;
    (void)now;
    return false;
}

bool light_sensor_latest_pair(LightSensorSnapshot *snapshot, uint32_t now) {
    (void)now;
    if (!snapshot) return false;
    *snapshot = light_pair;
    return true;
}

static bool photocell_latest(uint8_t channel, uint16_t *adc_raw,
                             uint32_t *millivolts, uint32_t *age_ms,
                             uint32_t now) {
    if (channel > 2u || !photocell_valid[channel] || !adc_raw ||
        !millivolts || !age_ms ||
        (uint32_t)(now - photocell_sample_at[channel]) > 1000u)
        return false;
    *adc_raw = photocell_adc[channel];
    *millivolts = 0u;
    *age_ms = now - photocell_sample_at[channel];
    return true;
}

bool photocell_sensor_latest(uint16_t *adc_raw, uint32_t *millivolts,
                             uint32_t *age_ms, uint32_t now) {
    return photocell_latest(0u, adc_raw, millivolts, age_ms, now);
}

bool photocell_sensor_latest_second(uint16_t *adc_raw, uint32_t *millivolts,
                                    uint32_t *age_ms, uint32_t now) {
    return photocell_latest(1u, adc_raw, millivolts, age_ms, now);
}

bool photocell_sensor_latest_third(uint16_t *adc_raw, uint32_t *millivolts,
                                   uint32_t *age_ms, uint32_t now) {
    return photocell_latest(2u, adc_raw, millivolts, age_ms, now);
}

static int require(bool condition, const char *message) {
    if (!condition)
        fprintf(stderr, "ABVM photocell disconnect smoke failure: %s\n",
                message);
    return condition;
}

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    FILE *file = fopen(argv[1], "rb");
    if (!file) return 2;
    fseek(file, 0, SEEK_END);
    long length = ftell(file);
    rewind(file);
    uint8_t *image = malloc((size_t)length);
    if (!image || fread(image, 1, (size_t)length, file) != (size_t)length)
        return 2;
    fclose(file);

    AbvmVm vm;
    uint8_t bad_channel = 0u;
    uint16_t bad_adc = 0u;
    bool ok = require(abvm_init(&vm, image, (size_t)length), "ABP image") &&
        require(guard_runtime_init(&vm), "v10 descriptor") &&
        require(guard_runtime_photocell_threshold_enabled(),
                "threshold policy enabled") &&
        require(guard_runtime_photocell_disconnect_threshold() == 40u,
                "threshold value") &&
        require(!guard_runtime_photocell_tripped(), "initially untripped");

    if (ok) {
        GuardOpticalSnapshot before_start;
        ok = require(!guard_runtime_capture_optical_snapshot(1000u,100u,30u,&before_start),
                     "capture cannot be used while Guard is stopped");
    }

    photocell_adc[1] = 39u;
    if (ok) {
        ok = require(!guard_runtime_photocells_ready(
                         1000u, &bad_channel, &bad_adc),
                     "startup rejects a below-threshold reading") &&
             require(bad_channel == 2u && bad_adc == 39u,
                     "startup reports the failing channel/value") &&
             require(!guard_runtime_start(1000u),
                     "Guard start remains blocked");
    }

    photocell_adc[1] = 500u;
    if (ok) {
        ok = require(guard_runtime_photocells_ready(
                         1000u, &bad_channel, &bad_adc),
                     "all sensors pass startup check") &&
             require(guard_runtime_start(1000u), "Guard starts") &&
             require(abvm_start_route(&vm, 8u, 1000u),
                     "macro route starts");
    }

    /* Capture actual per-sensor ages without changing Guard/VM state. This
     * exercises the real Guard reader and the existing return-window helper,
     * but uses synthetic classification; production resume stays disabled. */
    if (ok) {
        GuardOpticalSnapshot snap;
        OpticalReturnWindow w;
        light_pair.primary_age_ms=20u;
        light_pair.secondary_age_ms=30u;
        photocell_sample_at[0]=990u; photocell_sample_at[1]=980u;
        photocell_sample_at[2]=970u;
        ok = require(guard_runtime_capture_optical_snapshot(1000u,100u,30u,&snap),
                     "fresh five-channel snapshot") &&
             require(snap.lux_tenths[0]==10000u && snap.photocell_adc[2]==500u &&
                     snap.sample_at[0]==980u && snap.sample_at[1]==970u &&
                     snap.sample_at[2]==990u && snap.sample_at[4]==970u,
                     "capture preserves channel values and individual timestamps") &&
             require(optical_return_init(&w,1u,1u,1u,2u,50u,100u,200u),
                     "return window initializes") &&
             require(optical_return_observe(&w,1u,1u,1u,1000u,snap.sample_at,
                     0x1fu,true,true,false)==OPTICAL_RETURN_WAIT,
                     "first captured sample starts window") &&
             require(optical_return_observe(&w,1u,1u,1u,1001u,snap.sample_at,
                     0x1fu,true,true,false)==OPTICAL_RETURN_WAIT && w.count==1u,
                     "repeated real snapshot is not counted");
        if(ok) {
            photocell_sample_at[0]=1040u; photocell_sample_at[1]=1030u;
            photocell_sample_at[2]=1020u;
            ok = require(guard_runtime_capture_optical_snapshot(1050u,100u,30u,&snap),
                         "new five-channel snapshot") &&
                 require(optical_return_observe(&w,1u,1u,1u,1050u,snap.sample_at,
                         0x1fu,true,true,false)==OPTICAL_RETURN_STABLE,
                         "distinct snapshots complete test window");
        }
        if(ok) {
            photocell_sample_at[2]=1010u;
            ok = require(guard_runtime_capture_optical_snapshot(1050u,100u,30u,&snap),
                         "cross-sensor skew boundary is inclusive");
            photocell_sample_at[2]=1009u;
            ok = ok && require(!guard_runtime_capture_optical_snapshot(1050u,100u,30u,&snap) &&
                         snap.sample_at[0]==0u && snap.lux_tenths[0]==0u,
                         "cross-sensor skew rejects and clears output");
            photocell_sample_at[2]=1020u;
            photocell_valid[2]=false;
            ok = ok && require(!guard_runtime_capture_optical_snapshot(1050u,100u,30u,&snap),
                               "missing photocell rejected");
            photocell_valid[2]=true;
            light_pair.secondary_valid=false;
            ok = ok && require(!guard_runtime_capture_optical_snapshot(1050u,100u,30u,&snap),
                               "missing BH rejected");
            light_pair.secondary_valid=true;
            light_pair.secondary_present=false;
            ok = ok && require(!guard_runtime_capture_optical_snapshot(1050u,100u,30u,&snap),
                               "absent BH rejected even if valid flag is inconsistent");
            light_pair.secondary_present=true;
            photocell_adc[0]=4096u;
            ok = ok && require(!guard_runtime_capture_optical_snapshot(1050u,100u,30u,&snap),
                               "out-of-range ADC rejected");
            photocell_adc[0]=500u;
            light_pair.primary_age_ms=101u;
            ok = ok && require(!guard_runtime_capture_optical_snapshot(1050u,100u,30u,&snap),
                               "old BH rejected");
            light_pair.primary_age_ms=20u;
            ok = ok && require(!guard_runtime_capture_optical_snapshot(1050u,1001u,30u,&snap) &&
                               !guard_runtime_capture_optical_snapshot(1050u,100u,251u,&snap),
                               "invalid bounds rejected");
            light_pair.primary_age_ms=8u; light_pair.secondary_age_ms=7u;
            photocell_sample_at[0]=UINT32_MAX-9u;
            photocell_sample_at[1]=0u; photocell_sample_at[2]=1u;
            ok = ok && require(guard_runtime_capture_optical_snapshot(5u,100u,30u,&snap) &&
                               snap.sample_at[0]==UINT32_MAX-2u &&
                               snap.sample_at[2]==UINT32_MAX-9u &&
                               snap.sample_at[3]==0u,
                               "timestamps survive uint32 wrap");
        }
        light_pair.primary_age_ms=light_pair.secondary_age_ms=0u;
        for (unsigned channel=0u;channel<3u;channel++) photocell_sample_at[channel]=1000u;
    }

    uint32_t now = 1000u;
    for (uint8_t sample = 0u; ok && sample < 7u; ++sample) {
        now += 25u;
        photocell_adc[1] = 25u;
        for (uint8_t channel = 0u; channel < 3u; ++channel)
            photocell_sample_at[channel] = now;
        guard_runtime_service(&vm, now);
        ok = require(!guard_runtime_photocell_tripped() &&
                     vm.status == ABVM_STATUS_RUNNING,
                     "fewer than 8 low samples do not pause the macro");
    }
    if (ok) {
        now += 25u;
        for (uint8_t channel = 0u; channel < 3u; ++channel)
            photocell_sample_at[channel] = now;
        guard_runtime_service(&vm, now);
        GuardRuntimeEvent event;
        ok = require(guard_runtime_photocell_tripped(),
                     "8th low sample trips the connection policy") &&
             require(vm.status == ABVM_STATUS_PAUSED,
                     "trip pauses the macro") &&
             require(guard_runtime_take_event(&event) &&
                     event.type == GUARD_EVENT_PHOTOCELL_TRIPPED &&
                     event.context == 2u && event.lux_tenths == 25u,
                     "trip event identifies channel and ADC reading") &&
             require(!guard_runtime_photocells_recovered(),
                     "trip requires sensor recovery") &&
             require(!guard_runtime_resume(),
                     "resume is blocked before recovery");
    }

    for (uint8_t sample = 0u; ok && sample < 7u; ++sample) {
        now += 25u;
        for (uint8_t channel = 0u; channel < 3u; ++channel) {
            photocell_adc[channel] = 500u;
            photocell_sample_at[channel] = now;
        }
        guard_runtime_service(&vm, now);
        ok = require(!guard_runtime_photocells_recovered(),
                     "7 good samples are not enough to resume");
    }
    if (ok) {
        now += 25u;
        for (uint8_t channel = 0u; channel < 3u; ++channel)
            photocell_sample_at[channel] = now;
        guard_runtime_service(&vm, now);
        ok = require(guard_runtime_photocells_recovered(),
                     "all three sensors need 8 fresh good samples") &&
             require(abvm_resume(&vm, now) &&
                     guard_runtime_resume() &&
                     vm.status == ABVM_STATUS_RUNNING &&
                     !guard_runtime_photocell_tripped(),
                     "manual resume succeeds after recovery");
    }
    if (ok) {
        now += 25u;
        photocell_valid[0] = false;
        guard_runtime_photocell_safety_service(&vm, now);
        GuardRuntimeEvent event;
        ok = require(guard_runtime_photocell_tripped() &&
                     vm.status == ABVM_STATUS_PAUSED,
                     "stale photocell data fails closed while running") &&
             require(guard_runtime_take_event(&event) &&
                     event.type == GUARD_EVENT_PHOTOCELL_TRIPPED &&
                     event.context == 1u && event.lux_tenths == UINT16_MAX,
                     "stale-data event identifies the channel") &&
             require(!guard_runtime_photocells_recovered() &&
                     !guard_runtime_resume(),
                     "stale channel also blocks resume");
    }

    free(image);
    return ok ? 0 : 1;
}