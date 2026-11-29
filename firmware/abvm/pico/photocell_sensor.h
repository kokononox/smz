#ifndef AMS_ABVM_PHOTOCELL_SENSOR_H
#define AMS_ABVM_PHOTOCELL_SENSOR_H

#include <stdbool.h>
#include <stdint.h>

/* Read-only ADC telemetry for the experimental bare-LDR voltage divider.
 * GP28 is ADC2 (physical Pico pin 34); it is not physical pin 28. */
#define PHOTOCELL_ADC_GPIO 28u
#define PHOTOCELL_ADC_CHANNEL 2u

void photocell_sensor_init(uint32_t now);
void photocell_sensor_service(uint32_t now);
bool photocell_sensor_latest(uint16_t *adc_raw, uint32_t *millivolts,
                             uint32_t *age_ms, uint32_t now);
void photocell_sensor_capture_start(void);
void photocell_sensor_capture_cancel(void);
bool photocell_sensor_capture_finish(uint16_t *adc_center);

#endif