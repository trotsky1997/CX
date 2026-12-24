// SPDX-License-Identifier: Apache-2.0
#include "cxabi.h"
#include "cxrt.hpp"

extern "C" uint64_t cxabi_jobs_v1(uint64_t count, int32_t requested) noexcept {
    return cxrt::jobs(count, requested);
}

extern "C" int cxabi_parallel_v1(uint64_t count, int32_t requested, cxabi_action_v1 action,
                                 void *context, uint64_t *failed) noexcept {
    if (failed) {
        // Null means no output and is never dereferenced.
        // SAFETY: the C caller provides a writable uint64_t slot for this call.
        [[cx::unsafe("pointer_deref")]] { *failed = count; }
    }
    if (!count)
        return CXABI_OK;
    if (!action)
        return CXABI_INVALID_ARGUMENT;
    try {
        const auto result = cxrt::dispatch_result(count, requested, action, context);
        if (!result && result.error().kind == cxrt::DispatchFailure::invalid_action)
            return CXABI_INVALID_ARGUMENT;
        const auto index = result ? *result : result.error().index;
        if (failed) {
            // Dispatch has joined every callback before returning this result.
            // SAFETY: the same caller-owned output stays writable until return.
            [[cx::unsafe("pointer_deref")]] { *failed = index; }
        }
        return index == count ? CXABI_OK : CXABI_ACTION_FAILED;
    } catch (...) {
        return CXABI_RUNTIME_FAILED;
    }
}
