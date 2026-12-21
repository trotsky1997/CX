// SPDX-License-Identifier: Apache-2.0
#include "cxabi.h"
#include "cxrt.hpp"

extern "C" uint64_t cxabi_jobs_v1(uint64_t count, int32_t requested) noexcept {
    return cxrt::jobs(count, requested);
}

extern "C" int cxabi_parallel_v1(uint64_t count, int32_t requested, cxabi_action_v1 action,
                                 void *context, uint64_t *failed) noexcept {
    if (failed)
        *failed = count;
    if (!count)
        return CXABI_OK;
    if (!action)
        return CXABI_INVALID_ARGUMENT;
    try {
        const auto index = cxrt::dispatch(count, requested, action, context);
        if (failed)
            *failed = index;
        return index == count ? CXABI_OK : CXABI_ACTION_FAILED;
    } catch (...) {
        return CXABI_RUNTIME_FAILED;
    }
}
