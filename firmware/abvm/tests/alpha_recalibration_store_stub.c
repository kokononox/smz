#include <stdbool.h>
#include <stdint.h>

/* Host-only stand-in for the persistent-store clear API in Alpha smoke tests. */
bool calibration_store_recal_required_clear(uint8_t profile_id) {
    return profile_id >= 1u && profile_id <= 9u;
}
