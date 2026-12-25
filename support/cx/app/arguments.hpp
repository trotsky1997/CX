#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_APP_BUILDING_MODULE
#include <cx/core/owned_text.hpp>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#endif

namespace cx::app {

enum class ArgumentMode : std::uint8_t { flag, value };
enum class Repetition : std::uint8_t { reject, last, append };

struct ArgumentOption {
    std::string_view name;
    std::optional<char> short_name{};
    ArgumentMode mode = ArgumentMode::flag;
    Repetition repetition = Repetition::reject;
};

enum class ArgumentErrorReason : std::uint8_t {
    invalid_specification, unknown_option, missing_value, repeated_option,
    unexpected_value, embedded_nul, invalid_utf8,
};

class ArgumentError {
    ArgumentErrorReason reason_;
    std::size_t argument_index_;
    std::optional<std::size_t> byte_offset_;
  public:
    constexpr ArgumentError(ArgumentErrorReason reason, std::size_t index,
                            std::optional<std::size_t> offset = {}) noexcept
        : reason_(reason), argument_index_(index), byte_offset_(offset) {}
    [[nodiscard]] constexpr ArgumentErrorReason reason() const noexcept { return reason_; }
    [[nodiscard]] constexpr std::size_t argument_index() const noexcept { return argument_index_; }
    [[nodiscard]] constexpr std::optional<std::size_t> byte_offset() const noexcept { return byte_offset_; }
    constexpr bool operator==(const ArgumentError &) const noexcept = default;
};

class ParsedArguments {
  public:
    struct OptionValue { std::string name; std::vector<Text> values; };
  private:
    std::vector<OptionValue> options_;
    std::vector<Text> positionals_;
    friend Result<ParsedArguments, ArgumentError>
    parse_arguments(std::span<const ArgumentOption>, std::span<const std::string_view>);
  public:
    [[nodiscard]] const std::vector<Text> &positionals() const & noexcept { return positionals_; }
    void positionals() && = delete;
    void positionals() const && = delete;
    [[nodiscard]] const std::vector<Text> *find(std::string_view long_name) const & noexcept {
        for (const auto &option : options_)
            if (option.name == long_name) return &option.values;
        return nullptr;
    }
    void find(std::string_view) const && = delete;
};

[[nodiscard]] inline Result<ParsedArguments, ArgumentError>
parse_arguments(std::span<const ArgumentOption> specification,
                std::span<const std::string_view> arguments) {
    const auto valid_name = [](std::string_view name) noexcept {
        if (name.empty()) return false;
        for (std::size_t i = 0; i < name.size(); ++i) {
            const unsigned char c = static_cast<unsigned char>(name[i]);
            const bool alpha_num = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                                   (c >= '0' && c <= '9');
            if (!alpha_num && !(c == '-' && i != 0)) return false;
        }
        return true;
    };
    for (std::size_t i = 0; i < specification.size(); ++i) {
        const auto &option = specification[i];
        if (!valid_name(option.name) ||
            (option.short_name && !(((*option.short_name >= 'a' && *option.short_name <= 'z') ||
                                     (*option.short_name >= 'A' && *option.short_name <= 'Z') ||
                                     (*option.short_name >= '0' && *option.short_name <= '9')))) ||
            (option.mode == ArgumentMode::flag && option.repetition == Repetition::append))
            return std::unexpected(ArgumentError(ArgumentErrorReason::invalid_specification, 0));
        for (std::size_t j = 0; j < i; ++j)
            if (specification[j].name == option.name ||
                (option.short_name && specification[j].short_name == option.short_name))
                return std::unexpected(ArgumentError(ArgumentErrorReason::invalid_specification, 0));
    }

    ParsedArguments result;
    bool options_enabled = true;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const auto arg = arguments[i];
        if (arg.find('\0') != std::string_view::npos)
            return std::unexpected(ArgumentError(ArgumentErrorReason::embedded_nul, i,
                                                 arg.find('\0')));
        const auto checked = TextView::check(arg);
        if (!checked)
            return std::unexpected(ArgumentError(ArgumentErrorReason::invalid_utf8, i,
                                                 checked.error().byte_offset()));
        if (options_enabled && arg == "--") { options_enabled = false; continue; }

        const ArgumentOption *selected = nullptr;
        std::string_view value;
        bool has_attached_value = false;
        if (options_enabled && arg.size() > 2 && arg.substr(0, 2) == "--") {
            const auto equal = arg.find('=', 2);
            const auto name = arg.substr(2, equal == std::string_view::npos ? arg.size() - 2 : equal - 2);
            for (const auto &candidate : specification)
                if (candidate.name == name) { selected = &candidate; break; }
            if (equal != std::string_view::npos) { value = arg.substr(equal + 1); has_attached_value = true; }
            if (!selected) return std::unexpected(ArgumentError(ArgumentErrorReason::unknown_option, i));
        } else if (options_enabled && arg.size() == 2 && arg[0] == '-' && arg[1] != '-') {
            for (const auto &candidate : specification)
                if (candidate.short_name && *candidate.short_name == arg[1]) { selected = &candidate; break; }
            if (!selected) return std::unexpected(ArgumentError(ArgumentErrorReason::unknown_option, i));
        } else if (options_enabled && arg.size() > 1 && arg[0] == '-' && arg[1] != '-') {
            return std::unexpected(ArgumentError(ArgumentErrorReason::unknown_option, i));
        } else {
            auto text = Text::from_utf8(arg);
            result.positionals_.push_back(std::move(*text));
            continue;
        }

        // Option-specific errors identify the spelling, even when its
        // value occupies the next token. Invalid value errors identify that value.
        const auto option_index = i;
        if (selected->mode == ArgumentMode::flag) {
            if (has_attached_value)
                return std::unexpected(ArgumentError(ArgumentErrorReason::unexpected_value, i));
            value = {};
        } else if (!has_attached_value) {
            if (i + 1 >= arguments.size() || (options_enabled && arguments[i + 1] == "--"))
                return std::unexpected(ArgumentError(ArgumentErrorReason::missing_value, i));
            value = arguments[++i];
            if (value.find('\0') != std::string_view::npos)
                return std::unexpected(ArgumentError(ArgumentErrorReason::embedded_nul, i, value.find('\0')));
            const auto value_check = TextView::check(value);
            if (!value_check)
                return std::unexpected(ArgumentError(ArgumentErrorReason::invalid_utf8, i,
                                                     value_check.error().byte_offset()));
        }
        ParsedArguments::OptionValue *stored = nullptr;
        for (auto &entry : result.options_)
            if (entry.name == selected->name) { stored = &entry; break; }
        if (stored && selected->repetition == Repetition::reject)
            return std::unexpected(ArgumentError(ArgumentErrorReason::repeated_option, option_index));
        auto owned = Text::from_utf8(value);
        if (!stored) {
            result.options_.push_back(ParsedArguments::OptionValue{std::string(selected->name), {}});
            stored = &result.options_.back();
        }
        if (selected->repetition == Repetition::last) stored->values.clear();
        stored->values.push_back(std::move(*owned));
    }
    return result;
}

} // namespace cx::app


