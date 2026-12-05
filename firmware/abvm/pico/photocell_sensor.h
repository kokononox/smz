#ifndef AMS_ABVM_PHOTOCELL_SENSOR_H
#define AMS_ABVM_PHOTOCELL_SENSOR_H

#include <stdbool.h>
#include <stdint.h>

/* Read-only ADC telemetry for three bare-LDR voltage dividers.
 * Sensor order is GP28/ADC2, GP27/ADC1, GP26/ADC0. */
#define PHOTOCELL_SENSOR_COUNT 3u
#define PHOTOCELL_1_GPIO 28u
#define PHOTOCELL_2_GPIO 27u
#define PHOTOCELL_3_GPIO 26u
#define PHOTOCELL_ADC_GPIO PHOTOCELL_1_GPIO
#define PHOTOCELL_ADC_CHANNEL 2u

void photocell_sensor_init(uint32_t now);
void photocell_sensor_service(uint32_t now);
bool photocell_sensor_latest_channel(uint8_t channel, uint16_t *adc_raw,
                                     uint32_t *millivolts, uint32_t *age_ms,
                                     uint32_t now);
/* Backwards-compatible accessor for the original GP28 photocell. */
bool photocell_sensor_latest(uint16_t *adc_raw, uint32_t *millivolts,
                             uint32_t *age_ms, uint32_t now);
void photocell_sensor_capture_start(void);
void photocell_sensor_capture_cancel(void);
bool photocell_sensor_capture_finish(uint16_t *adc_center);

#endif