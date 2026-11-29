#include "photocell_sensor.h"
#include "hardware/adc.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static uint16_t adc_value;
static uint configured_gpio;
static uint selected_channel;
static bool adc_initialized;

void adc_init(void) { adc_initialized = true; }
void adc_gpio_init(uint gpio) { configured_gpio = gpio; }
void adc_select_input(uint input) { selected_channel = input; }
uint16_t adc_read(void) { return adc_value; }

int main(void) {
    uint16_t raw = 0u;
    uint32_t millivolts = 0u;
    uint32_t age_ms = 0u;

    adc_value = 2048u;
    photocell_sensor_init(0u);
    assert(adc_initialized);
    assert(configured_gpio == 28u && selected_channel == 2u);
    photocell_sensor_service(0u);
    assert(photocell_sensor_latest(&raw, &millivolts, &age_ms, 0u));
    assert(raw == 2048u && millivolts == 1650u && age_ms == 0u);

    adc_value = 4095u;
    photocell_sensor_service(24u); /* Not due yet. */
    assert(photocell_sensor_latest(&raw, &millivolts, &age_ms, 24u));
    assert(raw == 2048u && age_ms == 24u);

    photocell_sensor_service(25u);
    assert(photocell_sensor_latest(&raw, &millivolts, &age_ms, 25u));
    assert(raw == 3072u && millivolts == 2476u && age_ms == 0u);

    assert(!photocell_sensor_latest(&raw, &millivolts, &age_ms, 1026u));
    photocell_sensor_capture_start();
    adc_value = 1000u;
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