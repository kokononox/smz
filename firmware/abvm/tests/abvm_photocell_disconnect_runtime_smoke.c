#include "abvm_vm.h"
#include "guard_runtime.h"
#include "light_sensor.h"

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