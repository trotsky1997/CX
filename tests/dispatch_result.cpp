// SPDX-License-Identifier: Apache-2.0
#include "runtime/cxrt.hpp"
#include <stdexcept>

namespace {
void require(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
}
struct Calls { unsigned count = 0; };
int action(void *context, std::uint64_t index) {
    auto &calls = *static_cast<Calls *>(context);
    ++calls.count;
    return index == 2 ? 1 : 0;
}
int successful(void *context, std::uint64_t) {
    ++static_cast<Calls *>(context)->count;
    return 0;
}
int throwing(void *, std::uint64_t index) {
    if (index == 1) throw std::runtime_error("callback");
    return 0;
}
}
int main() {
    auto empty = cxrt::dispatch_result(0, 1, nullptr, nullptr);
    require(empty && *empty == 0, "an empty batch accepts a null callback");
    auto invalid = cxrt::dispatch_result(4, 1, nullptr, nullptr);
    require(!invalid && invalid.error().kind == cxrt::DispatchFailure::invalid_action && invalid.error().index == 4,
            "invalid callback is a typed failure");
    Calls failed;
    auto result = cxrt::dispatch_result(9, 1, action, &failed);
    require(!result && result.error().kind == cxrt::DispatchFailure::callback_failed && result.error().index == 2,
            "typed callback failure preserves its index");
    require(failed.count == 3, "pending sequential callbacks stop after failure");
    Calls completed;
    auto success = cxrt::dispatch_result(5, 1, successful, &completed);
    require(success && *success == 5 && completed.count == 5, "every successful callback completes exactly once");
    auto exception = cxrt::dispatch_result(5, 1, throwing, nullptr);
    require(!exception && exception.error().index == 1, "C++ exceptions stay inside callback dispatch");
    Calls legacy;
    require(cxrt::dispatch(5, 1, action, &legacy) == 2, "legacy C++ wrapper preserves the failed index");
}
