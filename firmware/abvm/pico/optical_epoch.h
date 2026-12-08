#ifndef AMS_OPTICAL_EPOCH_H
#define AMS_OPTICAL_EPOCH_H
#include <stdbool.h>
#include <stdint.h>

/* Volatile process-local change token, never a persistent revision. Once the
 * counter would wrap, fail closed until a reboot; 0 means not yet initialized. */
typedef struct OpticalEpoch { uint32_t value; bool exhausted; } OpticalEpoch;
static inline void optical_epoch_advance(OpticalEpoch *e) {
    if (!e || e->exhausted) return;
    if (e->value == UINT32_MAX) e->exhausted = true;
    else ++e->value;
}
static inline bool optical_epoch_get(const OpticalEpoch *e, uint32_t *out) {
    if (!e || !out || !e->value || e->exhausted) return false;
    *out = e->value;
    return true;
}
#endif
