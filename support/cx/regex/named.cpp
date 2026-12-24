// SPDX-License-Identifier: Apache-2.0

#include <cx/regex/named.hpp>

#include <cctype>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx {
namespace {

struct Rewrite {
    std::string pattern;
    std::vector<std::pair<std::string, std::size_t>> names;
    // For every rewritten byte boundary, the corresponding original boundary.
    std::vector<std::size_t> source_offset;
};

bool name_start(char c) noexcept {
    const auto u = static_cast<unsigned char>(c);
    return (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') || c == '_';
}
bool name_char(char c) noexcept {
    const auto u = static_cast<unsigned char>(c);
    return name_start(c) || (u >= '0' && u <= '9');
}

Result<Rewrite, RegexError> rewrite(std::string_view src) {
    Rewrite out;
    out.pattern.reserve(src.size());
    out.source_offset.reserve(src.size() + 1);
    std::size_t groups = 0;
    bool in_class = false;

    auto emit = [&](char c, std::size_t source) {
        out.pattern.push_back(c);
        out.source_offset.push_back(source);
    };
    auto invalid = [](std::size_t at) -> Result<Rewrite, RegexError> {
        return std::unexpected(RegexError{RegexErrorCode::invalid_pattern, at, true});
    };

    for (std::size_t i = 0; i < src.size();) {
        const char c = src[i];
        if (c == '\\') {
            if (!in_class && i + 2 < src.size() && src[i + 1] == 'k' && src[i + 2] == '<')
                return invalid(i);
            emit(c, i++);
            if (i < src.size()) emit(src[i], i++);
            continue;
        }
        if (in_class) {
            emit(c, i++);
            if (c == ']') in_class = false;
            continue;
        }
        if (c == '[') {
            in_class = true;
            emit(c, i++);
            continue;
        }
        if (c == '(' && i + 3 < src.size() && src[i + 1] == '?' && src[i + 2] == '<') {
            if (src[i + 3] == '=' || src[i + 3] == '!') return invalid(i);
            const std::size_t name_begin = i + 3;
            std::size_t close = name_begin;
            while (close < src.size() && src[close] != '>') ++close;
            if (close == src.size() || close == name_begin || !name_start(src[name_begin]))
                return invalid(i);
            for (std::size_t k = name_begin + 1; k < close; ++k)
                if (!name_char(src[k])) return invalid(k);
            const std::string name(src.substr(name_begin, close - name_begin));
            for (const auto& existing : out.names)
                if (existing.first == name) return invalid(name_begin);
            ++groups;
            out.names.emplace_back(name, groups);
            emit('(', i);
            i = close + 1;
            continue;
        }
        if (c == '(' && (i + 3 < src.size()) && src[i + 1] == '?' && src[i + 2] == '<' &&
                         (src[i + 3] == '=' || src[i + 3] == '!'))
            return invalid(i);
        if (c == '(') {
            if (i + 1 >= src.size() || src[i + 1] != '?') ++groups;
            else if (i + 2 < src.size() && (src[i + 2] == '=' || src[i + 2] == '!')) {
                emit('(', i++); emit('?', i++); emit(src[i], i++);
                continue;
            } else if (i + 2 < src.size() && src[i + 2] == ':') {
                emit('(', i++); emit('?', i++); emit(':', i++);
                continue;
            }
        }
        emit(c, i++);
    }
    out.source_offset.push_back(src.size());
    return out;
}

} // namespace

Result<NamedRegex, RegexError> NamedRegex::compile(TextView pattern, RegexOptions options) {
    const std::string_view source = pattern.utf8();
    if (source.size() > options.max_pattern_bytes)
        return std::unexpected(RegexError{RegexErrorCode::pattern_limit, 0, false});
    auto converted = rewrite(source);
    if (!converted) return std::unexpected(converted.error());

    auto view = TextView::check(std::string_view(converted->pattern));
    if (!view) return std::unexpected(RegexError{RegexErrorCode::invalid_pattern, 0, false});
    auto compiled = Regex::compile(*view, options);
    if (!compiled) {
        RegexError error = compiled.error();
        if (error.has_offset && error.offset < converted->source_offset.size())
            error.offset = converted->source_offset[error.offset];
        return std::unexpected(error);
    }
    std::vector<NameIndex> names;
    names.reserve(converted->names.size());
    for (auto& entry : converted->names)
        names.push_back(NameIndex{std::move(entry.first), entry.second});
    return NamedRegex(std::move(*compiled), std::move(names));
}

std::optional<std::size_t> NamedRegex::group_index(std::string_view name) const noexcept {
    for (const NameIndex& entry : names_)
        if (entry.name == name) return entry.group;
    return std::nullopt;
}

std::optional<RegexCapture> NamedRegex::capture(const RegexMatch& match,
                                                std::string_view name) const noexcept {
    const auto index = group_index(name);
    if (!index || *index == 0 || *index > match.groups.size()) return std::nullopt;
    const RegexCapture result = match.groups[*index - 1];
    return result.matched ? std::optional<RegexCapture>(result) : std::nullopt;
}

} // namespace cx
