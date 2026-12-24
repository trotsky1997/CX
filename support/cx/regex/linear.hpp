#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <stop_token>
#include <string_view>
#include <vector>
#include <utility>

namespace cx {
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
class LinearRegex {
    linear_regex_detail::Program program_;
    LinearRegexOptions options_;
    LinearRegex(linear_regex_detail::Program program, LinearRegexOptions options)
        : program_(std::move(program)), options_(options) {}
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
} // namespace cx
