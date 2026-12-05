#ifndef AMS_ABVM_PHOTOCELL_SENSOR_H
#define AMS_ABVM_PHOTOCELL_SENSOR_H

#include <stdbool.h>
#include <stdint.h>

/* Read-only ADC telemetry for the experimental bare-LDR voltage dividers.
 * GP28 is ADC2 (physical Pico pin 34); GP27 is ADC1 (physical pin 32);
 * GP26 is ADC0 (physical pin 31). Confirm the third input's wiring before
 * enabling it on production hardware. */
#define PHOTOCELL_ADC_GPIO 28u
#define PHOTOCELL_ADC_CHANNEL 2u
#define PHOTOCELL_SECOND_ADC_GPIO 27u
#define PHOTOCELL_SECOND_ADC_CHANNEL 1u
#define PHOTOCELL_THIRD_ADC_GPIO 26u
#define PHOTOCELL_THIRD_ADC_CHANNEL 0u

void photocell_sensor_init(uint32_t now);
void photocell_sensor_service(uint32_t now);
bool photocell_sensor_latest(uint16_t *adc_raw, uint32_t *millivolts,
                             uint32_t *age_ms, uint32_t now);
bool photocell_sensor_latest_second(uint16_t *adc_raw, uint32_t *millivolts,
                                    uint32_t *age_ms, uint32_t now);
bool photocell_sensor_latest_third(uint16_t *adc_raw, uint32_t *millivolts,
                                   uint32_t *age_ms, uint32_t now);
void photocell_sensor_capture_start(void);
void photocell_sensor_capture_cancel(void);
bool photocell_sensor_capture_finish(uint16_t *adc_center);
bool photocell_sensor_capture_finish_pair(uint16_t *first_center,
                                          uint16_t *second_center);
bool photocell_sensor_capture_finish_triple(uint16_t *first_center,
                                            uint16_t *second_center,
                                            uint16_t *third_center);

#endif
