#include "photocell_sensor.h"

#include "hardware/adc.h"

#define PHOTOCELL_SAMPLE_INTERVAL_MS 25u
#define PHOTOCELL_FRESH_MS 1000u
#define PHOTOCELL_AVERAGE_COUNT 8u
#define PHOTOCELL_ADC_MAX 4095u
#define PHOTOCELL_REFERENCE_MV 3300u
#define PHOTOCELL_CAPTURE_CAPACITY 240u
#define PHOTOCELL_CAPTURE_MIN_SAMPLES 40u

static uint16_t sample_window[PHOTOCELL_AVERAGE_COUNT];
static uint32_t sample_sum;
static uint32_t next_sample_at;
static uint32_t latest_sample_at;
static uint16_t latest_adc_raw;
static uint8_t sample_count;
static uint8_t sample_cursor;
static bool sample_valid;
static uint16_t capture_samples[PHOTOCELL_CAPTURE_CAPACITY];
static uint16_t capture_count;
static bool capture_active;

static bool reached(uint32_t now, uint32_t due) {
    return (int32_t)(now - due) >= 0;
}

void photocell_sensor_init(uint32_t now) {
    for (uint8_t i = 0u; i < PHOTOCELL_AVERAGE_COUNT; ++i)
        sample_window[i] = 0u;
    sample_sum = 0u;
    sample_count = 0u;
    sample_cursor = 0u;
    sample_valid = false;
    capture_count = 0u;
    capture_active = false;
    latest_adc_raw = 0u;
    latest_sample_at = 0u;
    next_sample_at = now;

    adc_init();
    adc_gpio_init(PHOTOCELL_ADC_GPIO);
    adc_select_input(PHOTOCELL_ADC_CHANNEL);
}

void photocell_sensor_service(uint32_t now) {
    if (!reached(now, next_sample_at)) return;

    uint16_t value = (uint16_t)(adc_read() & PHOTOCELL_ADC_MAX);
    if (sample_count < PHOTOCELL_AVERAGE_COUNT) {
        sample_window[sample_cursor] = value;
        sample_sum += value;
        ++sample_count;
    } else {
        sample_sum -= sample_window[sample_cursor];
        sample_window[sample_cursor] = value;
        sample_sum += value;
    }
    sample_cursor = (uint8_t)((sample_cursor + 1u) % PHOTOCELL_AVERAGE_COUNT);
    latest_adc_raw = (uint16_t)((sample_sum + sample_count / 2u) / sample_count);
    if(capture_active&&capture_count<PHOTOCELL_CAPTURE_CAPACITY)
        capture_samples[capture_count++]=latest_adc_raw;
    latest_sample_at = now;
    sample_valid = true;
    next_sample_at = now + PHOTOCELL_SAMPLE_INTERVAL_MS;
}

bool photocell_sensor_latest(uint16_t *adc_raw, uint32_t *millivolts,
                             uint32_t *age_ms, uint32_t now) {
    if (!sample_valid || !adc_raw || !millivolts || !age_ms ||
        (uint32_t)(now - latest_sample_at) > PHOTOCELL_FRESH_MS)
        return false;

    *adc_raw = latest_adc_raw;
    *millivolts = (latest_adc_raw * PHOTOCELL_REFERENCE_MV +
                   PHOTOCELL_ADC_MAX / 2u) / PHOTOCELL_ADC_MAX;
    *age_ms = now - latest_sample_at;
    return true;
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