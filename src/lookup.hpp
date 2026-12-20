// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace cx::lookup {
enum class Scope { names, tree, volatile_input };

// This is a negative-lookup index, not a preprocessor. A literal test needs
// the candidate basename in addition to positive compiler depfile entries.
// An unresolved test watches the entire project directory listing.
inline Scope queries(std::string_view source, std::vector<std::string> &headers) {
    using std::string_view;
    constexpr auto none = string_view::npos;
    std::vector<size_t> splices;
    std::string joined;
    size_t begin = 0;
    for (auto i = source.find('\\'); i != none; i = source.find('\\', i + 1)) {
        auto nl = source.find_first_not_of(" \t\v\f", i + 1);
        if (nl != none && (source[nl] == '\n' || source[nl] == '\r')) {
            joined += source.substr(begin, i - begin);
            splices.push_back(joined.size());
            if (source[nl] == '\r' && nl + 1 < source.size() && source[nl + 1] == '\n')
                ++nl;
            begin = nl + 1;
            i = nl;
        }
    }
    if (begin) {
        joined += source.substr(begin);
        source = joined;
    }
    // The vast majority of C++ headers have no negative lookups. Search for
    // the less frequent 'h' in has_ first. Ordinary token-pasting macros
    // need no lexical pass unless they can form a lookup operator.
    bool needs_lexing = false, uses_embed = false;
    for (size_t h = source.find("has_"); h != none; h = source.find("has_", h + 4)) {
        auto part = source.substr(h + 4);
        if (part.starts_with("embed")) {
            uses_embed = true;
            needs_lexing = true;
        }
        if (part.starts_with("include"))
            needs_lexing = true;
    }
    const auto uncertain = uses_embed ? Scope::volatile_input : Scope::tree;
    if (source.contains("%:%:"))
        return uncertain;
    for (size_t p = source.find("##"); !needs_lexing && p != none; p = source.find("##", p + 1)) {
        size_t left = source.find_last_not_of(" \t", p - 1);
        size_t right = source.find_first_not_of(" \t", p + 2);
        auto rhs = right == none ? string_view{} : source.substr(right);
        if (rhs.starts_with("include") || rhs.starts_with("embed") || rhs.starts_with("/") ||
            (left != none &&
             (source[left] == '/' || (left >= 5 && source.substr(left - 5, 6) == "__has_"))))
            needs_lexing = true;
    }
    if (!needs_lexing)
        return Scope::names;
    // Store offsets of real preprocessing tokens. Comments become whitespace;
    // strings keep their exact bytes so a quoted header can still be read.
    std::string code;
    const char *bytes = source.data();
    std::vector<size_t> tests, pastes;
    for (size_t i = 0; i < source.size();) {
        const char c = bytes[i];
        const char second = i + 1 < source.size() ? bytes[i + 1] : 0;
        if (c == '/' && (second == '/' || second == '*')) {
            size_t end;
            if (source[i + 1] == '/') {
                end = source.find_first_of("\r\n", i + 2);
                if (end == none)
                    end = source.size();
            } else {
                end = source.find("*/", i + 2);
                if (end == none)
                    return uncertain;
                end += 2;
            }
            if (code.empty())
                code.assign(source);
            for (; i < end; ++i)
                if (source[i] != '\r' && source[i] != '\n')
                    code[i] = ' ';
        } else if (c == 'R' && second == '"') {
            auto delimiter = source.find('(', i + 2);
            if (delimiter == none || delimiter - i > 18)
                return uncertain;
            auto closer = ")" + std::string(source.substr(i + 2, delimiter - i - 2)) + "\"";
            size_t end = source.find(closer, delimiter + 1);
            if (end == none)
                return uncertain;
            // Raw literals undo splicing. Ambiguous closing delimiters require
            // a conservative answer instead of hiding a later directive.
            if (auto cut = std::lower_bound(splices.begin(), splices.end(), i);
                cut != splices.end() && *cut < end + closer.size())
                return uncertain;
            i = end + closer.size();
        } else if (c == '"' || c == '\'') {
            if (c == '\'' && i > 0 && source[i - 1] >= '0' && source[i - 1] <= '9' &&
                i + 1 < source.size() && source[i + 1] >= '0' && source[i + 1] <= '9') {
                ++i;
                continue;
            }
            ++i;
            while (i < source.size() && source[i] != c) {
                if (source[i] == '\r' || source[i] == '\n')
                    return uncertain;
                if (source[i] == '\\')
                    ++i;
                ++i;
            }
            if (i >= source.size())
                return uncertain;
            ++i;
        } else {
            if (c == '#' && second == '#')
                pastes.push_back(i);
            if (c == '_' && second == '_' && source.substr(i).starts_with("__has_"))
                tests.push_back(i);
            ++i;
        }
    }

    const string_view processed = code.empty() ? source : string_view(code);
    for (size_t p : pastes) {
        size_t last = processed.find_last_not_of(" \t", p - 1);
        size_t next = processed.find_first_not_of(" \t", p + 2);
        auto rhs = next == none ? string_view{} : processed.substr(next);
        if (rhs.starts_with("include") || rhs.starts_with("embed") ||
            rhs.starts_with("has_include") || rhs.starts_with("has_embed"))
            return uncertain;
        if (last != none && last >= 5 && processed.substr(last - 5, 6) == "__has_") {
            // libstdc++ declares traits as "struct __has_##name".
            if (last < 6)
                return uncertain;
            auto end = processed.find_last_not_of(" \t", last - 6);
            if (end == none)
                return uncertain;
            auto first = processed.find_last_of(" \t\n\r", end);
            first = first == none ? 0 : first + 1;
            auto prefix = processed.substr(first, end - first + 1);
            if (prefix != "struct" && prefix != "class")
                return uncertain;
        }
    }
    auto word = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               c == '_';
    };
    for (auto start : tests) {
        // Clang's own headers contain names such as Ident__has_embed.
        if (start && word(processed[start - 1]))
            continue;
        auto token = processed.substr(start);
        bool embed = token.starts_with("__has_embed");
        if (!embed && !token.starts_with("__has_include"))
            continue;
        size_t pos = start + (embed ? 11 : 13);
        if (!embed && processed.substr(pos).starts_with("_next"))
            pos += 5;
        if (pos < processed.size() && word(processed[pos]))
            continue;
        auto i = processed.find_first_not_of(" \t\v\f", pos);
        if (i == none || processed[i] == '\n' || processed[i] == '\r' || processed[i] == ')')
            continue;
        if (processed[i] != '(')
            return uncertain;
        // __has_embed distinguishes a present but empty file from a nonempty
        // file, even without a positive depfile entry. A name guard cannot
        // establish that property. Never reuse the unobserved probe.
        if (embed)
            return Scope::volatile_input;
        i = processed.find_first_not_of(" \t\v\f", i + 1);
        if (i == none || (processed[i] != '<' && processed[i] != '"'))
            return uncertain;
        auto end = processed.find(processed[i] == '<' ? '>' : '"', i + 1);
        if (end == none)
            return uncertain;
        auto path = source.substr(i + 1, end - i - 1);
        if (path.empty() || path.find_first_of("\\\r\n") != none || path.contains("/*") ||
            path.contains("//"))
            return uncertain;
        headers.emplace_back(path);
    }
    return Scope::names;
}
} // namespace cx::lookup
