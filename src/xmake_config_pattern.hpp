// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "migration_ir.hpp"
#include <cctype>
#include <string_view>
#include <utility>

namespace cx::migration::xmake {

struct ConfigTemplatePattern {
    enum class Mode {
        default_braces,
        at_delimited,
        custom_delimited
    };

    Mode mode = Mode::default_braces;
    string open;
    string close;
    bool identifier_only = false;
    bool allow_leading_digit = false;
};

namespace detail {
inline bool parse_literal_segment(std::string_view pattern, size_t &i, bool stop_on_capture,
                                  string &out) {
    while (i < pattern.size()) {
        char c = pattern[i];
        if (c == '%') {
            if (i + 1 >= pattern.size())
                return false;
            auto next = static_cast<unsigned char>(pattern[i + 1]);
            if (!std::ispunct(next))
                return false;
            out.push_back(pattern[i + 1]);
            i += 2;
            continue;
        }
        if (c == '(') {
            if (stop_on_capture)
                return true;
            return false;
        }
        if (c == ')' || c == '.' || c == '+' || c == '-' || c == '*' || c == '?' ||
            c == '[' || c == ']')
            return false;
        if (c == '^' && i == 0)
            return false;
        if (c == '$' && i + 1 == pattern.size())
            return false;
        auto uc = static_cast<unsigned char>(c);
        if (uc < 0x20 || uc == 0x7f)
            return false;
        out.push_back(c);
        ++i;
    }
    return !stop_on_capture;
}

inline bool is_config_identifier(std::string_view key, bool allow_leading_digit) {
    if (key.empty())
        return false;
    auto first = static_cast<unsigned char>(key.front());
    if (allow_leading_digit) {
        if (!std::isalnum(first) && first != '_')
            return false;
    } else {
        if (!std::isalpha(first) && first != '_')
            return false;
    }
    for (size_t i = 1; i < key.size(); ++i) {
        auto c = static_cast<unsigned char>(key[i]);
        if (!std::isalnum(c) && c != '_')
            return false;
    }
    return true;
}
} // namespace detail

inline ConfigTemplatePattern parse_config_pattern(std::string_view pattern, const Location &at) {
    if (pattern.empty())
        return {};

    size_t i = 0;
    string open;
    if (!detail::parse_literal_segment(pattern, i, true, open) || i >= pattern.size() ||
        pattern[i] != '(')
        at.error("custom Lua template patterns require a manual rule", "generator");

    ++i;
    size_t cap_end = pattern.find(')', i);
    if (cap_end == std::string_view::npos)
        at.error("custom Lua template patterns require a manual rule", "generator");

    std::string_view cap = pattern.substr(i, cap_end - i);
    bool identifier_only = false;
    bool allow_leading_digit = false;
    if (cap == ".-") {
        identifier_only = false;
    } else if (cap == "[%w_]+" || cap == "[A-Za-z0-9_]+") {
        identifier_only = true;
        allow_leading_digit = true;
    } else if (cap == "[%a_][%w_]*" || cap == "[A-Za-z_][A-Za-z0-9_]*") {
        identifier_only = true;
        allow_leading_digit = false;
    } else {
        at.error("custom Lua template patterns require a manual rule", "generator");
    }

    i = cap_end + 1;
    string close;
    if (!detail::parse_literal_segment(pattern, i, false, close) || i != pattern.size())
        at.error("custom Lua template patterns require a manual rule", "generator");

    if (open.empty() || close.empty() || open.size() > 64 || close.size() > 64)
        at.error("custom Lua template patterns require a manual rule", "generator");

    if (!identifier_only && open == "${" && close == "}")
        return {ConfigTemplatePattern::Mode::default_braces, {}, {}, false, false};
    if (!identifier_only && open == "@" && close == "@")
        return {ConfigTemplatePattern::Mode::at_delimited, {}, {}, false, false};
    return {ConfigTemplatePattern::Mode::custom_delimited, std::move(open), std::move(close),
            identifier_only, allow_leading_digit};
}

template <typename SubstituteFn>
inline string apply_config_pattern(const string &body, const ConfigTemplatePattern &tmpl,
                                   const Json &values, SubstituteFn &&substitute_fn) {
    if (tmpl.mode == ConfigTemplatePattern::Mode::default_braces)
        return substitute_fn(body, false);
    if (tmpl.mode == ConfigTemplatePattern::Mode::at_delimited)
        return substitute_fn(body, true);

    string out;
    out.reserve(body.size());
    const std::string_view view(body);
    size_t pos = 0;
    size_t cached_close = std::string_view::npos;

    while (pos < view.size()) {
        size_t next_open = view.find(tmpl.open, pos);
        if (next_open == std::string_view::npos) {
            out.append(view.substr(pos));
            break;
        }
        size_t key_start = next_open + tmpl.open.size();
        if (cached_close == std::string_view::npos || cached_close < key_start)
            cached_close = view.find(tmpl.close, key_start);
        if (cached_close == std::string_view::npos) {
            out.append(view.substr(pos));
            break;
        }

        size_t end = cached_close;
        std::string_view key = view.substr(key_start, end - key_start);
        string key_str(key);
        bool in_values = values.contains(key_str);
        bool valid_ident = detail::is_config_identifier(key, false);
        bool matches = tmpl.identifier_only
                           ? (detail::is_config_identifier(key, tmpl.allow_leading_digit) &&
                              (in_values || valid_ident))
                           : (in_values || valid_ident);

        if (!matches) {
            out.append(view.substr(pos, next_open + 1 - pos));
            pos = next_open + 1;
            continue;
        }

        out.append(view.substr(pos, next_open - pos));
        string probe = "@" + key_str + "@";
        string replaced = substitute_fn(probe, true);
        if (!in_values && replaced == probe)
            out.append(view.substr(next_open, end + tmpl.close.size() - next_open));
        else
            out.append(replaced);
        pos = end + tmpl.close.size();
    }
    return out;
}

} // namespace cx::migration::xmake
