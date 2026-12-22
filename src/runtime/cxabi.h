// SPDX-License-Identifier: Apache-2.0
// CX host ABI v1. No ownership, allocation or C++ exception crosses it.
#ifndef CX_HOST_ABI_H
#define CX_HOST_ABI_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#define CXABI_NOEXCEPT noexcept
#else
#define CXABI_NOEXCEPT
#endif
typedef int (*cxabi_action_v1)(void *context, uint64_t index);
enum {
    CXABI_OK = 0,
    CXABI_ACTION_FAILED = 1,
    CXABI_INVALID_ARGUMENT = 2,
    CXABI_RUNTIME_FAILED = 3
};

// A positive request is explicit. Zero selects the process CPU / memory budget.
// A nested automatic call made from a worker stays on that thread.
uint64_t cxabi_jobs_v1(uint64_t count, int32_t requested) CXABI_NOEXCEPT;

// Synchronous. On success every index in [0,count) runs exactly once.
// A nonzero action result cancels pending work. All running callbacks finish
// before this call returns. The optional failed index is count on success,
// otherwise the smallest failed index when the result is CXABI_ACTION_FAILED.
// Context belongs to the caller, stays alive until return, and must permit
// concurrent callbacks. If failed is non-null it names a writable uint64_t
// object that stays alive for this call; it must not race with callbacks.
int cxabi_parallel_v1(uint64_t count, int32_t requested, cxabi_action_v1 action,
                      void *context, uint64_t *failed) CXABI_NOEXCEPT;

#ifdef __cplusplus
}
#endif
#undef CXABI_NOEXCEPT
#endif
