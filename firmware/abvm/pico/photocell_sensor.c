#include "photocell_sensor.h"

#include "hardware/adc.h"

#define PHOTOCELL_SAMPLE_INTERVAL_MS 25u
#define PHOTOCELL_FRESH_MS 1000u
#define PHOTOCELL_AVERAGE_COUNT 8u
#define PHOTOCELL_ADC_MAX 4095u
#define PHOTOCELL_REFERENCE_MV 3300u
#define PHOTOCELL_CAPTURE_CAPACITY 240u
#define PHOTOCELL_CAPTURE_MIN_SAMPLES 40u

typedef struct {
    uint16_t sample_window[PHOTOCELL_AVERAGE_COUNT];
    uint32_t sample_sum;
    uint32_t latest_sample_at;
    uint16_t latest_adc_raw;
    uint8_t sample_count;
    uint8_t sample_cursor;
    bool sample_valid;
} PhotocellState;

static PhotocellState first_sensor;
static PhotocellState second_sensor;
static PhotocellState third_sensor;
static uint32_t next_sample_at;
static uint16_t capture_samples_first[PHOTOCELL_CAPTURE_CAPACITY];
static uint16_t capture_samples_second[PHOTOCELL_CAPTURE_CAPACITY];
static uint16_t capture_samples_third[PHOTOCELL_CAPTURE_CAPACITY];
static uint16_t capture_count;
static bool capture_active;

static bool reached(uint32_t now, uint32_t due) {
    return (int32_t)(now - due) >= 0;
}

static void reset_sensor(PhotocellState *sensor) {
    for (uint8_t i = 0u; i < PHOTOCELL_AVERAGE_COUNT; ++i)
        sensor->sample_window[i] = 0u;
    sensor->sample_sum = 0u;
    sensor->sample_count = 0u;
    sensor->sample_cursor = 0u;
    sensor->sample_valid = false;
    sensor->latest_adc_raw = 0u;
    sensor->latest_sample_at = 0u;
}

static uint16_t read_adc_channel(uint channel) {
    adc_select_input(channel);
    /* Discard the first conversion after switching the RP2040 ADC mux. */
    (void)adc_read();
    return (uint16_t)(adc_read() & PHOTOCELL_ADC_MAX);
}

static void record_sample(PhotocellState *sensor, uint16_t value,
                          uint32_t now) {
    if (sensor->sample_count < PHOTOCELL_AVERAGE_COUNT) {
        sensor->sample_window[sensor->sample_cursor] = value;
        sensor->sample_sum += value;
        ++sensor->sample_count;
    } else {
        sensor->sample_sum -= sensor->sample_window[sensor->sample_cursor];
        sensor->sample_window[sensor->sample_cursor] = value;
        sensor->sample_sum += value;
    }
    sensor->sample_cursor =
        (uint8_t)((sensor->sample_cursor + 1u) % PHOTOCELL_AVERAGE_COUNT);
    sensor->latest_adc_raw =
        (uint16_t)((sensor->sample_sum + sensor->sample_count / 2u) /
                   sensor->sample_count);
    sensor->latest_sample_at = now;
    sensor->sample_valid = true;
}

static bool latest(const PhotocellState *sensor, uint16_t *adc_raw,
                   uint32_t *millivolts, uint32_t *age_ms, uint32_t now) {
    if (!sensor->sample_valid || !adc_raw || !millivolts || !age_ms ||
        (uint32_t)(now - sensor->latest_sample_at) > PHOTOCELL_FRESH_MS)
        return false;

    *adc_raw = sensor->latest_adc_raw;
    *millivolts = (sensor->latest_adc_raw * PHOTOCELL_REFERENCE_MV +
                   PHOTOCELL_ADC_MAX / 2u) / PHOTOCELL_ADC_MAX;
    *age_ms = now - sensor->latest_sample_at;
    return true;
}

void photocell_sensor_init(uint32_t now) {
    reset_sensor(&first_sensor);
    reset_sensor(&second_sensor);
    reset_sensor(&third_sensor);
    capture_count = 0u;
    capture_active = false;
    next_sample_at = now;

    adc_init();
    adc_gpio_init(PHOTOCELL_ADC_GPIO);
    adc_gpio_init(PHOTOCELL_SECOND_ADC_GPIO);
    adc_gpio_init(PHOTOCELL_THIRD_ADC_GPIO);
    adc_select_input(PHOTOCELL_ADC_CHANNEL);
}

void photocell_sensor_service(uint32_t now) {
    if (!reached(now, next_sample_at)) return;

    record_sample(&first_sensor,
                  read_adc_channel(PHOTOCELL_ADC_CHANNEL), now);
    record_sample(&second_sensor,
                  read_adc_channel(PHOTOCELL_SECOND_ADC_CHANNEL), now);
    record_sample(&third_sensor,
                  read_adc_channel(PHOTOCELL_THIRD_ADC_CHANNEL), now);
    if (capture_active && first_sensor.sample_valid && second_sensor.sample_valid &&
        third_sensor.sample_valid && capture_count < PHOTOCELL_CAPTURE_CAPACITY) {
        capture_samples_first[capture_count] = first_sensor.latest_adc_raw;
        capture_samples_second[capture_count] = second_sensor.latest_adc_raw;
        capture_samples_third[capture_count] = third_sensor.latest_adc_raw;
        ++capture_count;
    }
    next_sample_at = now + PHOTOCELL_SAMPLE_INTERVAL_MS;
}

bool photocell_sensor_latest(uint16_t *adc_raw, uint32_t *millivolts,
                             uint32_t *age_ms, uint32_t now) {
    return latest(&first_sensor, adc_raw, millivolts, age_ms, now);
}

bool photocell_sensor_latest_second(uint16_t *adc_raw, uint32_t *millivolts,
                                    uint32_t *age_ms, uint32_t now) {
    return latest(&second_sensor, adc_raw, millivolts, age_ms, now);
}

bool photocell_sensor_latest_third(uint16_t *adc_raw, uint32_t *millivolts,
                                   uint32_t *age_ms, uint32_t now) {
    return latest(&third_sensor, adc_raw, millivolts, age_ms, now);
}

void photocell_sensor_capture_start(void) {
    capture_count = 0u;
    capture_active = true;
}

void photocell_sensor_capture_cancel(void) {
    capture_active = false;
    capture_count = 0u;
}

static bool capture_median(uint16_t samples[PHOTOCELL_CAPTURE_CAPACITY],
                           uint16_t count, uint16_t *center) {
    if (!center || count < PHOTOCELL_CAPTURE_MIN_SAMPLES) return false;
    for (uint16_t i = 1u; i < count; ++i) {
        uint16_t value = samples[i];
        uint16_t j = i;
        while (j > 0u && samples[j - 1u] > value) {
            samples[j] = samples[j - 1u];
            --j;
        }
        samples[j] = value;
    }
    uint16_t middle = (uint16_t)(count / 2u);
    *center = (count & 1u)
        ? samples[middle]
        : (uint16_t)(((uint32_t)samples[middle - 1u] +
                      samples[middle] + 1u) / 2u);
    return true;
}

bool photocell_sensor_capture_finish_pair(uint16_t *first_center,
                                          uint16_t *second_center) {
    if (!first_center || !second_center) return false;
    capture_active = false;
    bool valid = capture_median(capture_samples_first, capture_count,
                                first_center) &&
                 capture_median(capture_samples_second, capture_count,
                                second_center);
    capture_count = 0u;
    return valid;
}

bool photocell_sensor_capture_finish_triple(uint16_t *first_center,
                                            uint16_t *second_center,
                                            uint16_t *third_center) {
    if (!first_center || !second_center || !third_center) return false;
    capture_active = false;
    bool valid = capture_median(capture_samples_first, capture_count,
                                first_center) &&
                 capture_median(capture_samples_second, capture_count,
                                second_center) &&
                 capture_median(capture_samples_third, capture_count,
                                third_center);
    capture_count = 0u;
    return valid;
}

bool photocell_sensor_capture_finish(uint16_t *adc_center) {
    uint16_t unused_second_center;
    return photocell_sensor_capture_finish_pair(adc_center,
                                                &unused_second_center);
}
