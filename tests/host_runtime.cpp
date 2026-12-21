// SPDX-License-Identifier: Apache-2.0
#include "parallel.hpp"
#include "runtime/cxrt.hpp"
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>

extern "C" int check_c_client(void);

static void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}

int main() {
    check(check_c_client() == 0, "C ABI");
    check(cxrt::automatic_jobs({0, 0, 0, 0}) == 1, "floor");
    check(cxrt::automatic_jobs({127, UINT64_MAX, 0, 0}) == 32, "automatic ceiling");
    check(cxrt::automatic_jobs({12, UINT64_MAX, 150001, 100000}) == 2, "fractional quota");
    check(cxrt::automatic_jobs({12, UINT64_MAX, UINT64_MAX, 2}) == 12, "quota overflow");
    check(cxrt::automatic_jobs({32, 1792ull << 20, 0, 0}) == 2, "memory");
    check(cxrt::automatic_jobs({1, UINT64_MAX, 0, 0}) == 1, "affinity");
    std::array<std::atomic<unsigned>, 12001> seen{};
    cx::parallel_for(seen.size(), 6, [&](size_t index) {
        ++seen[index];
        check(cx::job_budget(99, 0) == 1, "recursive automatic worker budget");
    });
    for (auto &item : seen)
        check(item.load() == 1, "exactly once");
    std::atomic<int> calls{};
    cx::parallel_for(9, 3, [&](size_t) {
        cx::parallel_for(7, 0, [&](size_t) { ++calls; });
    });
    check(calls == 63, "nested dispatch");
    std::atomic<bool> released{false};
    bool propagated = false;
    try {
        cx::parallel_for(64, 2, [&](size_t index) {
            if (!index) {
                // Impose reverse completion order. Bound the wait if a
                // process with a thread limit can only run one worker.
                auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
                while (!released.load() && std::chrono::steady_clock::now() < deadline)
                    std::this_thread::yield();
                throw std::logic_error("first");
            }
            released.store(true);
            throw std::runtime_error("second");
        });
    } catch (const std::logic_error &e) {
        propagated = std::string(e.what()) == "first";
    }
    check(propagated, "lowest failing index");
    uint64_t failed = 0;
    auto callback = [](void *, uint64_t i) -> int {
        if (i == 8)
            throw 17;
        return 0;
    };
    check(cxabi_parallel_v1(100, 4, callback, nullptr, &failed) == CXABI_ACTION_FAILED &&
              failed == 8,
          "callback exception containment");
    check(cx::job_budget(64, 2) == 2, "worker budget restored");
    std::puts("C and C++ host runtime passed");
}
