#include "photocell_sensor.h"
#include "hardware/adc.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static uint16_t adc_values[3];
static uint configured_gpio_mask;
static uint selected_channel;
static bool adc_initialized;

void adc_init(void) { adc_initialized = true; }
void adc_gpio_init(uint gpio) { configured_gpio_mask |= 1u << gpio; }
void adc_select_input(uint input) { selected_channel = input; }
uint16_t adc_read(void) { return adc_values[selected_channel]; }

int main(void) {
    uint16_t raw = 0u;
    uint32_t millivolts = 0u;
    uint32_t age_ms = 0u;
    uint16_t raw2 = 0u;
    uint32_t millivolts2 = 0u;
    uint32_t age_ms2 = 0u;
    uint16_t raw3 = 0u;
    uint32_t millivolts3 = 0u;
    uint32_t age_ms3 = 0u;

    adc_values[2] = 2048u;
    adc_values[1] = 1000u;
    adc_values[0] = 3000u;
    photocell_sensor_init(0u);
    assert(adc_initialized);
    assert((configured_gpio_mask & (1u << 28u)) != 0u);
    assert((configured_gpio_mask & (1u << 27u)) != 0u);
    assert((configured_gpio_mask & (1u << 26u)) != 0u);
    assert(selected_channel == 2u);
    photocell_sensor_service(0u);
    assert(photocell_sensor_latest(&raw, &millivolts, &age_ms, 0u));
    assert(raw == 2048u && millivolts == 1650u && age_ms == 0u);
    assert(photocell_sensor_latest_second(&raw2, &millivolts2, &age_ms2, 0u));
    assert(raw2 == 1000u && millivolts2 == 806u && age_ms2 == 0u);
    assert(photocell_sensor_latest_third(&raw3, &millivolts3, &age_ms3, 0u));
    assert(raw3 == 3000u && millivolts3 == 2418u && age_ms3 == 0u);

    adc_values[2] = 4095u;
    adc_values[1] = 1200u;
    adc_values[0] = 3400u;
    photocell_sensor_service(24u); /* Not due yet. */
    assert(photocell_sensor_latest(&raw, &millivolts, &age_ms, 24u));
    assert(raw == 2048u && age_ms == 24u);

    photocell_sensor_service(25u);
    assert(photocell_sensor_latest(&raw, &millivolts, &age_ms, 25u));
    assert(raw == 3072u && millivolts == 2476u && age_ms == 0u);
    assert(photocell_sensor_latest_second(&raw2, &millivolts2, &age_ms2, 25u));
    assert(raw2 == 1100u && age_ms2 == 0u);
    assert(photocell_sensor_latest_third(&raw3, &millivolts3, &age_ms3, 25u));
    assert(raw3 == 3200u && age_ms3 == 0u);

    assert(!photocell_sensor_latest(&raw, &millivolts, &age_ms, 1026u));
    assert(!photocell_sensor_latest_second(&raw2, &millivolts2, &age_ms2, 1026u));
    assert(!photocell_sensor_latest_third(&raw3, &millivolts3, &age_ms3, 1026u));
    photocell_sensor_capture_start();
    adc_values[2] = 1000u;
    adc_values[1] = 1400u;
    adc_values[0] = 1800u;
    for (uint32_t i = 0u; i < 40u; ++i)
        photocell_sensor_service(1050u + i * 25u);
    uint16_t captured_center = 0u;
    uint16_t captured_center2 = 0u;
    assert(photocell_sensor_capture_finish_pair(&captured_center,
                                               &captured_center2));
    assert(captured_center == 1000u);
    assert(captured_center2 == 1400u);
    uint16_t captured_center3 = 0u;
    photocell_sensor_capture_start();
    for (uint32_t i = 0u; i < 40u; ++i)
        photocell_sensor_service(2050u + i * 25u);
    assert(photocell_sensor_capture_finish_triple(&captured_center,
                                                  &captured_center2,
                                                  &captured_center3));
    assert(captured_center == 1000u);
    assert(captured_center2 == 1400u);
    assert(captured_center3 == 1800u);
    photocell_sensor_capture_start();
    assert(!photocell_sensor_capture_finish(&captured_center));
    puts("Pico photocell ADC telemetry contracts passed");
    return 0;
}