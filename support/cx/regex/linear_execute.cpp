#include "linear.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace cx {

std::expected<LinearMatchResult, LinearRegexError>
LinearRegexProgram::run(std::string_view input, std::size_t start, bool full,
                 LinearRegexStop stop) const {
    using namespace linear_regex_detail;
    const auto fail = [](LinearRegexErrorCode code, std::size_t offset) {
        return std::expected<LinearMatchResult, LinearRegexError>(
            std::unexpected(LinearRegexError{code, offset}));
    };

    if (start > input.size()) return fail(LinearRegexErrorCode::invalid_range, input.size());
    if (input.size() > options_.max_input_bytes)
        return fail(LinearRegexErrorCode::input_limit, options_.max_input_bytes);
    if (program_.instructions.size() > options_.max_states)
        return fail(LinearRegexErrorCode::state_limit, 0);
    if (program_.start == none || program_.start >= program_.instructions.size())
        return fail(LinearRegexErrorCode::invalid_pattern, 0);

    std::size_t steps = 0;
    const auto tick = [&](std::size_t pos) -> std::optional<LinearRegexError> {
        if (stop.stop_requested()) return LinearRegexError{LinearRegexErrorCode::cancelled, pos};
        if (steps >= options_.max_steps) return LinearRegexError{LinearRegexErrorCode::step_limit, pos};
        ++steps;
        return std::nullopt;
    };

    for (std::size_t origin = start; origin <= input.size(); ++origin) {
        if (auto error = tick(origin)) return std::unexpected(*error);
        std::optional<std::size_t> longest;
        std::vector<std::uint32_t> seeds{program_.start};

        for (std::size_t pos = origin; ; ++pos) {
            std::vector<std::uint8_t> visited(program_.instructions.size(), 0);
            std::vector<std::uint32_t> stack = std::move(seeds);
            std::vector<std::uint32_t> active;
            while (!stack.empty()) {
                if (auto error = tick(pos)) return std::unexpected(*error);
                const auto id = stack.back();
                stack.pop_back();
                if (id == none || id >= program_.instructions.size())
                    return fail(LinearRegexErrorCode::invalid_pattern, pos);
                if (visited[id]) continue;
                visited[id] = 1;
                const auto& ins = program_.instructions[id];
                switch (ins.op) {
                case Op::split:
                    stack.push_back(ins.next);
                    stack.push_back(ins.alternate);
                    break;
                case Op::jump:
                    stack.push_back(ins.next);
                    break;
                case Op::begin:
                    if (pos == 0 || (options_.multiline && input[pos - 1] == '\n'))
                        stack.push_back(ins.next);
                    break;
                case Op::end:
                    if (pos == input.size() || (options_.multiline && input[pos] == '\n'))
                        stack.push_back(ins.next);
                    break;
                case Op::byte_set:
                case Op::accept:
                    active.push_back(id);
                    break;
                }
            }

            for (const auto id : active) {
                if (program_.instructions[id].op == Op::accept && (!full || pos == input.size()))
                    longest = pos;
            }
            if (pos == input.size() || (full && pos == input.size())) break;

            const auto byte = static_cast<unsigned char>(input[pos]);
            seeds.clear();
            for (const auto id : active) {
                if (auto error = tick(pos)) return std::unexpected(*error);
                const auto& ins = program_.instructions[id];
                if (ins.op == Op::byte_set &&
                    (ins.bytes[byte / 64] & (std::uint64_t{1} << (byte % 64))))
                    seeds.push_back(ins.next);
            }
            if (seeds.empty()) break;
        }

        if (longest) return LinearMatchResult{true, {origin, *longest}};
        if (full) break;
    }
    return LinearMatchResult{};
}

#if __has_include(<stop_token>)
std::expected<std::optional<LinearRegexMatch>, LinearRegexError>
LinearRegex::run(std::string_view input, std::size_t start, bool full, std::stop_token stop) const {
#if !defined(__STDC_HOSTED__) || __STDC_HOSTED__
    auto result = program_.run(input, start, full, stop);
#else
    // run is synchronous and never stores the hook. Keep the token alive
    // through the complete search, including its final cancellation check.
    LinearRegexStop hook{&stop, [](const void *token) noexcept {
        return static_cast<const std::stop_token *>(token)->stop_requested();
    }};
    auto result = program_.run(input, start, full, hook);
#endif
    if (!result) return std::unexpected(result.error());
    if (result->matched) return std::optional<LinearRegexMatch>{result->span};
    return std::optional<LinearRegexMatch>{};
}

std::expected<std::optional<LinearRegexMatch>, LinearRegexError>
LinearRegex::search(std::string_view input, std::size_t start, std::stop_token stop) const {
    return run(input, start, false, stop);
}

std::expected<std::optional<LinearRegexMatch>, LinearRegexError>
LinearRegex::full_match(std::string_view input, std::stop_token stop) const {
    return run(input, 0, true, stop);
}

#endif
} // namespace cx
