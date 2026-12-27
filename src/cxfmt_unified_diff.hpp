// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cxfmt_owned_view.hpp"
#include <algorithm>
#include <limits>
#include <vector>

namespace cx::fmt::detail {
// All representable size_t values fit digits10+1 ASCII digits. Write
// backwards into the bounded local array and append the exact extent.
inline void append_diff_decimal(std::string& out, std::size_t value) {
    char digits[std::numeric_limits<std::size_t>::digits10+1];
    std::size_t start = sizeof(digits);
    do {
        digits[--start] = static_cast<char>('0' + value%10);
        value /= 10;
    } while (value != 0);
    append_format_bytes(out, std::string_view(digits+start,sizeof(digits)-start));
}
inline std::string unified_diff_bytes(std::string_view before, std::string_view after,
                                      std::string_view filename) {
    if (before == after) return {};
    // The line extents are borrowed only within this synchronous operation.
    // The source owners remain live and unchanged until the output owns
    // every emitted byte. No line view escapes this function.
    const auto lines = [](std::string_view text) {
        std::vector<std::string_view> result;
        for (std::size_t begin = 0; begin < text.size();) {
            auto end = text.find('\n', begin);
            if (end == std::string_view::npos) end = text.size(); else ++end;
            result.push_back(text.substr(begin, end-begin)); begin = end;
        }
        return result;
    };
    const auto a = lines(before), b = lines(after);
    std::size_t first = 0, tail = 0;
    while (first < a.size() && first < b.size() && a[first] == b[first]) ++first;
    while (tail < a.size()-first && tail < b.size()-first && a[a.size()-1-tail] == b[b.size()-1-tail]) ++tail;
    const auto begin = first > 3 ? first-3 : 0;
    const auto a_end = std::min(a.size(), a.size()-tail+3), b_end = std::min(b.size(), b.size()-tail+3);
    std::string out;
    out += "--- a/"; append_format_bytes(out, filename);
    out += "\n+++ b/"; append_format_bytes(out, filename);
    out += "\n@@ -"; append_diff_decimal(out, a_end == begin ? begin : begin+1);
    out.push_back(','); append_diff_decimal(out, a_end-begin);
    out += " +"; append_diff_decimal(out, b_end == begin ? begin : begin+1);
    out.push_back(','); append_diff_decimal(out, b_end-begin);
    out += " @@\n";
    auto emit = [&](char marker, std::string_view line) {
        out.push_back(marker); append_format_bytes(out, line);
        if (line.empty() || line.back() != '\n') out += "\n\\ No newline at end of file\n";
    };
    for (auto i = begin; i < first; ++i) emit(' ', a[i]);
    for (auto i = first; i < a.size()-tail; ++i) emit('-', a[i]);
    for (auto i = first; i < b.size()-tail; ++i) emit('+', b[i]);
    for (auto i = a.size()-tail; i < a_end; ++i) emit(' ', a[i]);
    return out;
}
} // namespace cx::fmt::detail
