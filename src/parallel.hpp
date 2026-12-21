#pragma once
#include "runtime/cxabi.h"
#include <cstddef>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

namespace cx {
inline size_t job_budget(size_t count, int requested) {
    return static_cast<size_t>(cxabi_jobs_v1(count, requested));
}

// The action and all captured exceptions stay on CX's side of the C ABI.
// The runtime joins the workers before the stack-owned context expires.
template <class Action> void parallel_for(size_t count, int requested, Action action) {
    struct Batch {
        Action &run;
        size_t failed;
        std::exception_ptr error;
        std::mutex mutex;
    } batch{action, count, {}, {}};
    auto invoke = [](void *raw, uint64_t index) -> int {
        auto &b = *static_cast<Batch *>(raw);
        try {
            b.run(static_cast<size_t>(index));
            return 0;
        } catch (...) {
            std::lock_guard lock(b.mutex);
            if (index < b.failed) {
                b.failed = static_cast<size_t>(index);
                b.error = std::current_exception();
            }
            return 1;
        }
    };
    auto status = cxabi_parallel_v1(count, requested, invoke, &batch, nullptr);
    if (batch.error)
        std::rethrow_exception(batch.error);
    if (status != CXABI_OK)
        throw std::runtime_error("CX host runtime failed to execute a batch");
}
} // namespace cx
