#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#if __has_include(<stop_token>)
#include <stop_token>
#endif
#include <string_view>
#include <vector>
#include <utility>

namespace cx {
#if !defined(__STDC_HOSTED__) || __STDC_HOSTED__
using LinearRegexStop = std::stop_token;
#else
// Non-owning cancellation hook for the duration of a synchronous match.
// The caller supplies any synchronization needed by its stop state.
struct LinearRegexStop {
    const void *state = nullptr;
    bool (*requested)(const void *) noexcept = nullptr;
    bool stop_requested() const noexcept { return requested && requested(state); }
};
#endif
enum class LinearRegexErrorCode { invalid_pattern, unsupported, pattern_limit, input_limit,
                                  state_limit, step_limit, cancelled, invalid_range };
struct LinearRegexError {
    LinearRegexErrorCode code;
    std::size_t offset = 0;
};
struct LinearRegexOptions {
    bool ignore_case = false;
    bool multiline = false;
    bool dot_matches_newline = false;
    std::size_t max_pattern_bytes = 16384;
    std::size_t max_input_bytes = 4 * 1024 * 1024;
    std::size_t max_states = 4096;
    std::size_t max_steps = 4000000;
};
struct LinearRegexMatch { std::size_t begin = 0, end = 0; };
namespace linear_regex_detail {
inline constexpr std::uint32_t none = std::numeric_limits<std::uint32_t>::max();
enum class Op { byte_set, split, jump, begin, end, accept };
struct Instruction {
    Op op = Op::accept;
    std::array<std::uint64_t, 4> bytes{};
    std::uint32_t next = none;
    std::uint32_t alternate = none;
};
struct Program {
    std::vector<Instruction> instructions;
    std::uint32_t start = none;
};
}
// The owning program stays outside the result type so the same compiler
// and matcher can run with freestanding expected's bounded alternatives.
struct LinearMatchResult {
    bool matched = false;
    LinearRegexMatch span{};
};
class LinearRegexProgram {
    linear_regex_detail::Program program_;
    LinearRegexOptions options_;
public:
    // Replace the current program only after a successful compilation.
    std::expected<void, LinearRegexError> compile(std::string_view, LinearRegexOptions = {});
    std::expected<LinearMatchResult, LinearRegexError>
    run(std::string_view, std::size_t start, bool full, LinearRegexStop = {}) const;
};

// The owning wrapper is also available in a freestanding runtime with
// worker cancellation. The lower-level program keeps its callback ABI.
#if __has_include(<stop_token>)
class LinearRegex {
    LinearRegexProgram program_;
    LinearRegex() = default;
public:
    static std::expected<LinearRegex, LinearRegexError> compile(std::string_view,
                                                                LinearRegexOptions = {});
    // Byte-oriented Thompson-NFA subset, leftmost then longest. Parentheses
    // group without captures; backreferences and lookarounds are unsupported.
    std::expected<std::optional<LinearRegexMatch>, LinearRegexError>
    search(std::string_view, std::size_t start=0, std::stop_token = {}) const;
    std::expected<std::optional<LinearRegexMatch>, LinearRegexError>
    full_match(std::string_view, std::stop_token = {}) const;
private:
    std::expected<std::optional<LinearRegexMatch>, LinearRegexError>
    run(std::string_view, std::size_t start, bool full, std::stop_token) const;
};
#endif
} // namespace cx
