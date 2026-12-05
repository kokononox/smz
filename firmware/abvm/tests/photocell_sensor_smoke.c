#include "photocell_sensor.h"
#include "hardware/adc.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static uint16_t adc_values[3];
static uint configured_gpios[3];
static uint configured_gpio_count;
static uint selected_channel;
static bool adc_initialized;

void adc_init(void) { adc_initialized = true; }
void adc_gpio_init(uint gpio) {
    assert(configured_gpio_count < 3u);
    configured_gpios[configured_gpio_count++] = gpio;
}
void adc_select_input(uint input) { selected_channel = input; }
uint16_t adc_read(void) { return adc_values[selected_channel]; }

int main(void) {
    uint16_t raw = 0u;
    uint32_t millivolts = 0u;
    uint32_t age_ms = 0u;

    adc_values[2] = 2048u;
    adc_values[1] = 1000u;
    adc_values[0] = 3000u;
    photocell_sensor_init(0u);
    assert(adc_initialized);
    assert(configured_gpio_count == 3u);
    assert(configured_gpios[0] == 28u && configured_gpios[1] == 27u
           && configured_gpios[2] == 26u);
    photocell_sensor_service(0u);
    assert(photocell_sensor_latest(&raw, &millivolts, &age_ms, 0u));
    assert(raw == 2048u && millivolts == 1650u && age_ms == 0u);
    assert(photocell_sensor_latest_channel(2u, &raw, &millivolts, &age_ms, 0u));
    assert(raw == 1000u && millivolts == 806u && age_ms == 0u);
    assert(photocell_sensor_latest_channel(3u, &raw, &millivolts, &age_ms, 0u));
    assert(raw == 3000u && millivolts == 2418u && age_ms == 0u);
    assert(!photocell_sensor_latest_channel(0u, &raw, &millivolts, &age_ms, 0u));
    assert(!photocell_sensor_latest_channel(4u, &raw, &millivolts, &age_ms, 0u));

    adc_values[2] = 4095u;
    adc_values[1] = 3000u;
    adc_values[0] = 0u;
    photocell_sensor_service(24u); /* Not due yet. */
    assert(photocell_sensor_latest(&raw, &millivolts, &age_ms, 24u));
    assert(raw == 2048u && age_ms == 24u);

    photocell_sensor_service(25u);
    assert(photocell_sensor_latest(&raw, &millivolts, &age_ms, 25u));
    assert(raw == 3072u && millivolts == 2476u && age_ms == 0u);
    assert(photocell_sensor_latest_channel(2u, &raw, &millivolts, &age_ms, 25u));
    assert(raw == 2000u && millivolts == 1612u && age_ms == 0u);
    assert(photocell_sensor_latest_channel(3u, &raw, &millivolts, &age_ms, 25u));
    assert(raw == 1500u && millivolts == 1209u && age_ms == 0u);

    assert(!photocell_sensor_latest(&raw, &millivolts, &age_ms, 1026u));
    photocell_sensor_capture_start();
    adc_values[2] = 1000u;
    for (uint32_t i = 0u; i < 40u; ++i)
        photocell_sensor_service(1050u + i * 25u);
    uint16_t captured_center = 0u;
    assert(photocell_sensor_capture_finish(&captured_center));
    assert(captured_center == 1000u);
    photocell_sensor_capture_start();
    assert(!photocell_sensor_capture_finish(&captured_center));
    puts("Pico photocell ADC telemetry contracts passed");
    return 0;
}