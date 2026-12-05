#include "photocell_sensor.h"

#include "hardware/adc.h"

#define PHOTOCELL_SAMPLE_INTERVAL_MS 25u
#define PHOTOCELL_FRESH_MS 1000u
#define PHOTOCELL_AVERAGE_COUNT 8u
#define PHOTOCELL_ADC_MAX 4095u
#define PHOTOCELL_REFERENCE_MV 3300u
#define PHOTOCELL_CAPTURE_CAPACITY 240u
#define PHOTOCELL_CAPTURE_MIN_SAMPLES 40u

static const uint8_t adc_gpios[PHOTOCELL_SENSOR_COUNT] = {
    PHOTOCELL_1_GPIO, PHOTOCELL_2_GPIO, PHOTOCELL_3_GPIO
};
static const uint8_t adc_channels[PHOTOCELL_SENSOR_COUNT] = {2u, 1u, 0u};
static uint16_t sample_window[PHOTOCELL_SENSOR_COUNT][PHOTOCELL_AVERAGE_COUNT];
static uint32_t sample_sum[PHOTOCELL_SENSOR_COUNT];
static uint32_t next_sample_at;
static uint32_t latest_sample_at[PHOTOCELL_SENSOR_COUNT];
static uint16_t latest_adc_raw[PHOTOCELL_SENSOR_COUNT];
static uint8_t sample_count[PHOTOCELL_SENSOR_COUNT];
static uint8_t sample_cursor[PHOTOCELL_SENSOR_COUNT];
static bool sample_valid[PHOTOCELL_SENSOR_COUNT];
static uint16_t capture_samples[PHOTOCELL_CAPTURE_CAPACITY];
static uint16_t capture_count;
static bool capture_active;

static bool reached(uint32_t now, uint32_t due) {
    return (int32_t)(now - due) >= 0;
}

void photocell_sensor_init(uint32_t now) {
    for (uint8_t sensor = 0u; sensor < PHOTOCELL_SENSOR_COUNT; ++sensor) {
        for (uint8_t i = 0u; i < PHOTOCELL_AVERAGE_COUNT; ++i)
            sample_window[sensor][i] = 0u;
        sample_sum[sensor] = 0u;
        sample_count[sensor] = 0u;
        sample_cursor[sensor] = 0u;
        sample_valid[sensor] = false;
        latest_adc_raw[sensor] = 0u;
        latest_sample_at[sensor] = 0u;
    }
    capture_count = 0u;
    capture_active = false;
    next_sample_at = now;

    adc_init();
    for (uint8_t sensor = 0u; sensor < PHOTOCELL_SENSOR_COUNT; ++sensor)
        adc_gpio_init(adc_gpios[sensor]);
    adc_select_input(PHOTOCELL_ADC_CHANNEL);
}

static void record_sample(uint8_t sensor, uint16_t value, uint32_t now) {
    if (sample_count[sensor] < PHOTOCELL_AVERAGE_COUNT) {
        sample_window[sensor][sample_cursor[sensor]] = value;
        sample_sum[sensor] += value;
        ++sample_count[sensor];
    } else {
        sample_sum[sensor] -= sample_window[sensor][sample_cursor[sensor]];
        sample_window[sensor][sample_cursor[sensor]] = value;
        sample_sum[sensor] += value;
    }
    sample_cursor[sensor] =
        (uint8_t)((sample_cursor[sensor] + 1u) % PHOTOCELL_AVERAGE_COUNT);
    latest_adc_raw[sensor] = (uint16_t)(
        (sample_sum[sensor] + sample_count[sensor] / 2u) / sample_count[sensor]);
    if (sensor == 0u && capture_active &&
        capture_count < PHOTOCELL_CAPTURE_CAPACITY)
        capture_samples[capture_count++] = latest_adc_raw[sensor];
    latest_sample_at[sensor] = now;
    sample_valid[sensor] = true;
}

void photocell_sensor_service(uint32_t now) {
    if (!reached(now, next_sample_at)) return;

    for (uint8_t sensor = 0u; sensor < PHOTOCELL_SENSOR_COUNT; ++sensor) {
        adc_select_input(adc_channels[sensor]);
        /* Discard the first conversion after switching ADC inputs. */
        (void)adc_read();
        uint16_t value = (uint16_t)(adc_read() & PHOTOCELL_ADC_MAX);
        record_sample(sensor, value, now);
    }
    next_sample_at = now + PHOTOCELL_SAMPLE_INTERVAL_MS;
}

bool photocell_sensor_latest_channel(uint8_t channel, uint16_t *adc_raw,
                                     uint32_t *millivolts, uint32_t *age_ms,
                                     uint32_t now) {
    if (channel == 0u || channel > PHOTOCELL_SENSOR_COUNT ||
        !adc_raw || !millivolts || !age_ms)
        return false;

    uint8_t sensor = (uint8_t)(channel - 1u);
    if (!sample_valid[sensor] ||
        (uint32_t)(now - latest_sample_at[sensor]) > PHOTOCELL_FRESH_MS)
        return false;

    *adc_raw = latest_adc_raw[sensor];
    *millivolts = (latest_adc_raw[sensor] * PHOTOCELL_REFERENCE_MV +
                   PHOTOCELL_ADC_MAX / 2u) / PHOTOCELL_ADC_MAX;
    *age_ms = now - latest_sample_at[sensor];
    return true;
}

bool photocell_sensor_latest(uint16_t *adc_raw, uint32_t *millivolts,
                             uint32_t *age_ms, uint32_t now) {
    return photocell_sensor_latest_channel(
        1u, adc_raw, millivolts, age_ms, now);
}

void photocell_sensor_capture_start(void) {
    capture_count=0u;
    capture_active=true;
}

void photocell_sensor_capture_cancel(void) {
    capture_active=false;
    capture_count=0u;
}

bool photocell_sensor_capture_finish(uint16_t *adc_center) {
    if(!adc_center)return false;
    capture_active=false;
    if(capture_count<PHOTOCELL_CAPTURE_MIN_SAMPLES) {
        capture_count=0u;
        return false;
    }
    for(uint16_t i=1u;i<capture_count;++i) {
        uint16_t value=capture_samples[i];
        uint16_t j=i;
        while(j>0u&&capture_samples[j-1u]>value) {
            capture_samples[j]=capture_samples[j-1u];
            --j;
        }
        capture_samples[j]=value;
    }
    uint16_t middle=(uint16_t)(capture_count/2u);
    *adc_center=(capture_count&1u)?capture_samples[middle]:
        (uint16_t)(((uint32_t)capture_samples[middle-1u]+
                    capture_samples[middle]+1u)/2u);
    capture_count=0u;
    return true;
}