#include "abvm_vm.h"
#include "guard_runtime.h"
#include "light_sensor.h"

#include <stdio.h>
#include <stdlib.h>

static LightSensorSnapshot pair_snapshot = {
    .primary_valid = true,
    .secondary_present = true,
    .secondary_valid = true,
    .primary_lux_tenths = 1000u,
    .primary_age_ms = 0u,
    .secondary_lux_tenths = 1000u,
    .secondary_age_ms = 0u,
};
static const uint16_t photocell_adc[3] = {500u, 500u, 500u};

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
    *snapshot = pair_snapshot;
    return true;
}

static bool photocell_latest(uint8_t channel, uint16_t *adc_raw,
                             uint32_t *millivolts, uint32_t *age_ms,
                             uint32_t now) {
    (void)now;
    if (channel > 2u || !adc_raw || !millivolts || !age_ms) return false;
    *adc_raw = photocell_adc[channel];
    *millivolts = 0u;
    *age_ms = 0u;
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
        fprintf(stderr, "ABVM optical trigger smoke failure: %s\n", message);
    return condition;
}

static void observe_profile(AbvmVm *vm, uint8_t profile_id, uint32_t now) {
    uint32_t center_lux = 100u + (uint32_t)(profile_id - 1u) * 50u;
    uint32_t lux_tenths = center_lux * 10u;
    guard_runtime_observe_pair_with_triple_photocells(
        vm, lux_tenths, lux_tenths, true, 500u, true, 500u,
        true, 500u, now);
}

int main(int argc, char **argv) {
    if (argc != 4) return 2;
    unsigned profile_id = (unsigned)strtoul(argv[2], NULL, 10);
    unsigned expected_route = (unsigned)strtoul(argv[3], NULL, 10);
    if (profile_id < 6u || profile_id > 9u) return 2;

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
    bool ok = require(abvm_init(&vm, image, (size_t)length),
                      "ABP image verifies") &&
        require(guard_runtime_init(&vm), "v11 Guard descriptor initializes") &&
        require(guard_runtime_triple_photocell_enabled(),
                "three-photocell format remains active") &&
        require(guard_runtime_start(1000u), "Guard starts");

    if (ok) {
        observe_profile(&vm, 5u, 1000u);
        observe_profile(&vm, 5u, 1100u);
        ok = require(vm.status == ABVM_STATUS_RUNNING && vm.route_id == 8u,
                     "Game optical route starts unchanged");
    }
    if (ok) {
        observe_profile(&vm, (uint8_t)profile_id, 1200u);
        observe_profile(&vm, (uint8_t)profile_id, 1300u);
        if (expected_route == 0u) {
            ok = require(vm.route_id == 8u &&
                         guard_runtime_active_profile() == 5u,
                         "disabled optical interrupt leaves Game active");
        } else {
            ok = require(vm.route_id == expected_route &&
                         guard_runtime_active_profile() == profile_id,
                         "enabled optical interrupt enters its route");
        }
    }

    free(image);
    return ok ? 0 : 1;
}