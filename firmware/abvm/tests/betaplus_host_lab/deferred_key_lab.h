/* HOST-ONLY EXPERIMENT. Not a production queue; no firmware integration. */
#ifndef BETAPLUS_DEFERRED_KEY_LAB_H
#define BETAPLUS_DEFERRED_KEY_LAB_H
#if !defined(BETAPLUS_HOST_ONLY) || BETAPLUS_HOST_ONLY != 1
#error "This experiment must not be compiled into firmware"
#endif
#include <stdbool.h>
#include "abvm_vm.h"

typedef struct {
    AbvmEvent event;
    uint32_t generation, pc;
    bool occupied;
} DeferredKeyLab;
typedef enum { DEFER_EMPTY, DEFER_WAIT, DEFER_READY, DEFER_STALE } DeferredResult;
bool defer_key_capture(DeferredKeyLab *, const AbvmVm *, const AbvmEvent *);
DeferredResult defer_key_poll(DeferredKeyLab *, const AbvmVm *, bool usb_ready,
                              bool keyboard_locked, bool release_confirmed);
void defer_key_accepted(DeferredKeyLab *);
#endif
