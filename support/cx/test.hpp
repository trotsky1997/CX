#pragma once
#include <iostream>
#include <string_view>
#include <memory_resource>
#include <algorithm>
#include <cstddef>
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
        std::cerr << entry << " [" << argv[1] << "] expected " << sample.at("want") << ", got "
                  << actual << "\n";
    } catch (const std::exception &e) {
        std::cerr << entry << " [" << argv[1] << "] " << e.what() << "\n";
    }
    return 1;
}
// Measure allocations delegated to one explicit PMR resource in one thread.
class counting_resource final : public std::pmr::memory_resource {
    std::pmr::memory_resource *upstream = std::pmr::new_delete_resource();
    std::size_t current_ = 0, peak_ = 0, count_ = 0, total_ = 0;
    void *do_allocate(std::size_t bytes, std::size_t align) override {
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
} // namespace cx
