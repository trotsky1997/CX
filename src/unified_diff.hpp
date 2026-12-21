// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <utility>

namespace cx::preview {
using View = std::string_view;
using Lines = std::vector<View>;
using std::size_t;

inline constexpr size_t output_limit = 16 * 1024 * 1024;
class OutputLimit final : public std::length_error {
  public:
    OutputLimit() : std::length_error("unified diff output exceeds the remaining preview budget") {}
};

// This bounds emitted bytes, not the input snapshots or total allocation.
// Check each append before allocating/copying its payload. A caller can pass
// the remaining budget to bound a whole multi-file preview.
class Output {
    std::string bytes;
    size_t limit;

  public:
    explicit Output(size_t budget) : limit(budget) {}
    Output &operator+=(View value) {
        if (value.size() > limit - bytes.size())
            throw OutputLimit();
        bytes.append(value);
        return *this;
    }
    Output &operator+=(char value) {
        if (bytes.size() == limit)
            throw OutputLimit();
        bytes.push_back(value);
        return *this;
    }
    std::string take() { return std::move(bytes); }
};

inline View take_line(View &text) {
    auto pos = text.find('\n');
    auto line = text.substr(0, pos == View::npos ? text.size() : pos + 1);
    text.remove_prefix(line.size());
    return line;
}

inline Lines split(View text, size_t count) {
    Lines result;
    result.reserve(count);
    while (!text.empty())
        result.push_back(take_line(text));
    return result;
}

// Half-open intervals [a,b) and [x,y) in the old and new snapshots.
struct Change {
    size_t a, b, x, y;
};
using Changes = std::vector<Change>;
using Trace = std::vector<std::vector<size_t>>;

// At edit distance d, index k denotes k removals and d-k insertions.
// A tie prefers removal. This rule must be identical during reconstruction.
inline bool insert_at(const std::vector<size_t> &prev, size_t k) {
    return !k || (k < prev.size() && prev[k - 1] < prev[k]);
}

inline Changes reconstruct(const Trace &trace, Change all) {
    Changes changes;
    auto a = all.b, x = all.y;
    for (size_t d = trace.size() - 1; d; --d) {
        auto &prev = trace[d - 1];
        size_t k = (d + a - x) / 2;
        bool insert = insert_at(prev, k);
        auto old = insert ? k : k - 1;
        a = prev[old];
        x = a + d - 1 - 2 * old;
        auto b = a + !insert, y = x + insert;
        if (!changes.empty() && changes.back().a == b && changes.back().x == y) {
            changes.back().a = a;
            changes.back().x = x;
        } else
            changes.push_back({a, b, x, y});
    }
    std::reverse(changes.begin(), changes.end());
    return changes;
}

inline Changes edits(const Lines &left, const Lines &right) {
    size_t a = 0, b = left.size(), y = right.size();
    while (a < b && a < y && left[a] == right[a])
        ++a;
    while (b > a && y > a && left[b - 1] == right[y - 1]) {
        --b;
        --y;
    }
    Change all{a, b, a, y};
    if (a == b || a == y)
        return {all};

    // Bounded Myers search. Trim the exact prefix/suffix first. Very large
    // replacements can use one honest hunk instead of quadratic storage.
    Trace trace{{a}};
    size_t budget = 16 << 20;
    for (size_t d = 1; d <= 512; ++d) {
        trace.emplace_back();
        auto &prev = trace[d - 1];
        for (size_t k = 0; k <= d; ++k) {
            size_t i = insert_at(prev, k) ? prev[k] : prev[k - 1] + 1;
            size_t j = i + d - 2 * k;
            while (i < b && j < y && left[i].size() == right[j].size()) {
                if (left[i].size() > budget)
                    return {all};
                budget -= left[i].size();
                if (left[i] != right[j])
                    break;
                ++i;
                ++j;
            }
            trace.back().push_back(i);
            if (i == b && j == y)
                return reconstruct(trace, all);
        }
    }
    return {all};
}

inline std::string range(size_t first, size_t end) {
    auto text = std::to_string(first + (first != end));
    if (end - first != 1)
        text += "," + std::to_string(end - first);
    return text;
}

inline void emit(Output &out, char op, View line) {
    out += op;
    out += line;
    if (!line.ends_with('\n'))
        out += "\n\\ No newline at end of file\n";
}

inline void hunks(Output &out, const Lines &left, const Lines &right, const Changes &changes) {
    constexpr size_t context = 3;
    for (size_t i = 0; i < changes.size();) {
        auto first = changes[i];
        auto j = i + 1;
        while (j < changes.size() && changes[j].a - changes[j - 1].b <= 2 * context)
            ++j;
        auto last = changes[j - 1];
        const auto head = (std::min)(context, first.a);
        const auto tail = (std::min)(context, left.size() - last.b);
        size_t pos = first.a - head;
        out += "@@ -" + range(pos, last.b + tail) + " +" + range(first.x - head, last.y + tail) +
               " @@\n";
        for (; i < j; ++i) {
            const auto &edit = changes[i];
            while (pos < edit.a)
                emit(out, ' ', left[pos++]);
            while (pos < edit.b)
                emit(out, '-', left[pos++]);
            for (auto k = edit.x; k < edit.y; ++k)
                emit(out, '+', right[k]);
        }
        while (pos < last.b + tail)
            emit(out, ' ', left[pos++]);
    }
}

inline std::string unified(const std::string &name, View before, View after,
                           size_t budget = output_limit) {
    if (before == after)
        return {};
    if (name.empty() || name.find_first_of("\r\n\t\0", 0, 4) != std::string::npos)
        throw std::invalid_argument("invalid unified diff filename");
    Output out(budget);
    if (before.find('\0') != View::npos || after.find('\0') != View::npos) {
        out += "Binary files a/";
        out += name;
        out += " and b/";
        out += name;
        out += " differ\n";
        return out.take();
    }
    auto separator = name.find(' ') == std::string::npos ? "\n" : "\t\n";
    out += "--- a/";
    out += name;
    out += separator;
    out += "+++ b/";
    out += name;
    out += separator;
    auto count = [](View text) -> size_t {
        return std::count(text.begin(), text.end(), '\n') +
               (!text.empty() && !text.ends_with('\n'));
    };
    auto n = count(before), m = count(after);
    if (n > 1500000 || m > 1500000) {
        // Keep the line index bounded even for a source of only line breaks.
        out += "@@ -" + range(0, n) + " +" + range(0, m) + " @@\n";
        while (!before.empty())
            emit(out, '-', take_line(before));
        while (!after.empty())
            emit(out, '+', take_line(after));
        return out.take();
    }
    auto left = split(before, n), right = split(after, m);
    hunks(out, left, right, edits(left, right));
    return out.take();
}
} // namespace cx::preview
