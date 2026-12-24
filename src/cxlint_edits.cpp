// SPDX-License-Identifier: Apache-2.0
#include "cxlint.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace cx::lint {
namespace {
constexpr std::size_t max_output_size = 32u * 1024u * 1024u;

bool scalar_boundary(std::string_view text, std::size_t position) {
    return position == 0 || position == text.size() ||
           (static_cast<unsigned char>(text[position]) & 0xC0u) != 0x80u;
}

bool valid_utf8(std::string_view text) {
    std::size_t i = 0;
    while (i < text.size()) {
        const auto first = static_cast<unsigned char>(text[i]);
        if (first == 0) return false;
        if (first <= 0x7F) { ++i; continue; }
        std::size_t count = 0;
        std::uint32_t value = 0;
        if (first >= 0xC2 && first <= 0xDF) { count = 2; value = first & 0x1Fu; }
        else if (first >= 0xE0 && first <= 0xEF) { count = 3; value = first & 0x0Fu; }
        else if (first >= 0xF0 && first <= 0xF4) { count = 4; value = first & 0x07u; }
        else return false;
        if (count > text.size() - i) return false;
        for (std::size_t j = 1; j < count; ++j) {
            const auto next = static_cast<unsigned char>(text[i + j]);
            if ((next & 0xC0u) != 0x80u) return false;
            value = (value << 6u) | (next & 0x3Fu);
        }
        if ((count == 3 && value < 0x800u) || (count == 4 && value < 0x10000u) ||
            value > 0x10FFFFu || (value >= 0xD800u && value <= 0xDFFFu)) return false;
        i += count;
    }
    return true;
}
}

std::optional<std::string> apply_edits(std::string_view source, std::span<const Edit> edits,
                                       std::string& error) {
    error.clear();
    std::vector<const Edit*> ordered;
    ordered.reserve(edits.size());
    for (const auto& edit : edits) {
        if (edit.offset > source.size() || edit.length > source.size() - edit.offset) {
            error = "edit range is out of bounds"; return std::nullopt;
        }
        const auto end = edit.offset + edit.length;
        if (!scalar_boundary(source, edit.offset) || !scalar_boundary(source, end)) {
            error = "edit range splits a UTF-8 scalar"; return std::nullopt;
        }
        if (!valid_utf8(edit.replacement)) {
            error = "replacement contains NUL or malformed UTF-8"; return std::nullopt;
        }
        ordered.push_back(&edit);
    }
    std::sort(ordered.begin(), ordered.end(), [](const Edit* a, const Edit* b) {
        if (a->offset != b->offset) return a->offset < b->offset;
        if (a->length != b->length) return a->length < b->length;
        return a->replacement < b->replacement;
    });

    std::string result;
    std::size_t cursor = 0;
    const Edit* previous = nullptr;
    const auto append = [&](std::string_view piece) {
        if (piece.size() > max_output_size - result.size()) {
            error = "edited output exceeds size limit";
            return false;
        }
        result.append(piece);
        return true;
    };
    for (const Edit* edit : ordered) {
        if (previous && previous->offset == edit->offset &&
            previous->length == edit->length && previous->replacement == edit->replacement) continue;
        if (edit->offset < cursor || (previous && previous->offset == edit->offset)) {
            error = "edits overlap or request conflicting insertions";
            return std::nullopt;
        }
        if (!append(source.substr(cursor, edit->offset - cursor)) || !append(edit->replacement))
            return std::nullopt;
        cursor = edit->offset + edit->length;
        previous = edit;
    }
    if (!append(source.substr(cursor))) return std::nullopt;
    return result;
}

} // namespace cx::lint
