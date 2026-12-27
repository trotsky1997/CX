#pragma once
#include <iostream>
#include <string_view>
#include <memory_resource>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#if __cplusplus >= 202002L
#include <span>
#endif
#include <stdexcept>
#include <utility>
#include "criteria.hpp"

// Optional adapter for a tests/<scenario>.cpp executable. Each case gets a fresh process.
// The test explicitly calls the entry. TOML data cannot select arbitrary C++ code at runtime.
namespace cx {
using json = nlohmann::json;
template <class Check> int scenario(int argc, char **argv, std::string_view entry, Check check) {
    if (argc != 4 || entry != argv[3]) {
        std::cerr << "expected cx test for " << entry << "\n";
        return 2;
    }
    try {
        auto sample = json::parse(argv[2]);
        json actual = check(static_cast<const json &>(sample));
        std::cout << "CX_RESULT " << json{{"actual", actual}}.dump() << "\n";
        if (value_matches(actual, sample.at("want"), sample.value("tolerance", 0.)))
            return 0;
        std::cerr << entry << " [" << argv[1] << "] expected " << sample.at("want").dump() << ", got "
                  << actual.dump() << "\n";
    } catch (const std::exception &e) {
        std::cerr << entry << " [" << argv[1] << "] " << e.what() << "\n";
    }
    return 1;
}
// Measure allocations delegated to one explicit PMR resource in one thread.
class counting_resource final : public std::pmr::memory_resource {
    std::pmr::memory_resource *upstream;
    std::size_t current_ = 0, peak_ = 0, count_ = 0, total_ = 0;
    bool overflowed_ = false;
    void *do_allocate(std::size_t bytes, std::size_t align) override {
        auto maximum = (std::numeric_limits<std::size_t>::max)();
        if (maximum - total_ < bytes || count_ == maximum) {
            overflowed_ = true;
            throw std::bad_alloc();
        }
        void *p = upstream->allocate(bytes, align);
        current_ += bytes;
        total_ += bytes;
        ++count_;
        peak_ = std::max(peak_, current_);
        return p;
    }
    void do_deallocate(void *p, std::size_t bytes, std::size_t align) override {
        upstream->deallocate(p, bytes, align);
        current_ -= bytes;
    }
    bool do_is_equal(const std::pmr::memory_resource &r) const noexcept override {
        return this == &r;
    }

  public:
    counting_resource() : upstream(std::pmr::new_delete_resource()) {}
    explicit counting_resource(std::pmr::memory_resource &resource) : upstream(&resource) {}
    [[nodiscard]] bool valid() const noexcept { return !overflowed_; }
    [[nodiscard]] std::size_t peak() const noexcept { return peak_; }
    [[nodiscard]] std::size_t count() const noexcept { return count_; }
    [[nodiscard]] std::size_t total() const noexcept { return total_; }
    [[nodiscard]] std::size_t live() const noexcept { return current_; }
};
template <class Check>
int memory_scenario(int argc, char **argv, std::string_view entry, Check check) {
    if (argc != 4 || entry != argv[3])
        return 2;
    counting_resource tracker;
    try {
        const json sample = json::parse(argv[2]);
        json actual = check(sample, &tracker);
        if (!tracker.valid())
            throw std::overflow_error("PMR counter overflow");
        std::cout << "CX_RESULT "
                  << json{{"actual", actual},
                          {"peakExtraBytes", tracker.peak()},
                          {"remainingBytes", tracker.live()},
                          {"allocationCount", tracker.count()},
                          {"allocatedBytes", tracker.total()},
                          {"scope", "explicit PMR resource"}}
                         .dump()
                  << "\n";
        if (tracker.live() == 0 &&
            value_matches(actual, sample.at("want"), sample.value("tolerance", 0.)))
            return 0;
        std::cerr << "unexpected result or unreleased tracked allocations\n";
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
    }
    return 1;
}

// Only operations routed through this instance count. Use one instance per
// measured thread. The counter records potentially blocking calls even if
// the lock or future was ready, or the operation threw.
class resource_measurement {
    std::uint64_t copied_ = 0, blocking_ = 0;
    bool overflowed_ = false;

    void add(std::uint64_t &counter, std::uint64_t amount) {
        if (amount > (std::numeric_limits<std::uint64_t>::max)() - counter) {
            overflowed_ = true;
            throw std::overflow_error("resource counter overflow");
        }
        counter += amount;
    }

  public:
    counting_resource memory;
    resource_measurement() = default;
    explicit resource_measurement(std::pmr::memory_resource &upstream) : memory(upstream) {}
    resource_measurement(const resource_measurement &) = delete;
    resource_measurement &operator=(const resource_measurement &) = delete;

    // For a library operation with a documented byte count.
    void record_copy(std::uint64_t bytes) { add(copied_, bytes); }
#if defined(__cpp_lib_span)
    void copy_bytes(std::span<std::byte> destination, std::span<const std::byte> source) {
        if (source.size() > destination.size())
            throw std::length_error("copy exceeds the destination");
        if (!source.empty()) {
            record_copy(source.size());
            std::memmove(destination.data(), source.data(), source.size());
        }
    }
#endif
    template <class F, class... Args> decltype(auto) blocking_call(F &&f, Args &&...args) {
        add(blocking_, 1);
        return std::invoke(std::forward<F>(f), std::forward<Args>(args)...);
    }
    [[nodiscard]] std::uint64_t copied_bytes() const noexcept { return copied_; }
    [[nodiscard]] std::uint64_t blocking_call_count() const noexcept { return blocking_; }
    [[nodiscard]] bool valid() const noexcept { return !overflowed_ && memory.valid(); }
};

template <class Check>
int resource_scenario(int argc, char **argv, std::string_view entry, Check check,
                      std::pmr::memory_resource &upstream = *std::pmr::new_delete_resource()) {
    if (argc != 4 || entry != argv[3])
        return 2;
    resource_measurement tracker(upstream);
    try {
        const json sample = json::parse(argv[2]);
        json actual = check(sample, tracker);
        if (!tracker.valid())
            throw std::overflow_error("incomplete resource counters");
        std::cout << "CX_RESULT "
                  << json{{"actual", actual},
                          {"peakExtraBytes", tracker.memory.peak()},
                          {"remainingBytes", tracker.memory.live()},
                          {"allocationCount", tracker.memory.count()},
                          {"allocatedBytes", tracker.memory.total()},
                          {"copiedBytes", tracker.copied_bytes()},
                          {"blockingCallCount", tracker.blocking_call_count()},
                          {"scope", "explicit PMR resource and instrumented operations"}}
                         .dump()
                  << "\n";
        if (tracker.memory.live() == 0 &&
            value_matches(actual, sample.at("want"), sample.value("tolerance", 0.)))
            return 0;
        std::cerr << "unexpected result or unreleased tracked allocations\n";
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
    }
    return 1;
}
} // namespace cx
