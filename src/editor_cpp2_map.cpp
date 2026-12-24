// SPDX-License-Identifier: Apache-2.0
#include "pattern_consumers.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx {
namespace {

constexpr std::size_t kMaxSegments = 4096;
constexpr std::size_t kMaxUriBytes = 16384;

struct Position {
    std::int64_t line{};
    std::int64_t character{};
};

struct Range {
    Position start;
    Position end;
};

bool read_nonnegative_integer(const Json& value, std::int64_t& out) {
    if (!value.is_number_integer() && !value.is_number_unsigned()) return false;
    if (value.is_number_unsigned()) {
        const auto n = value.get<std::uint64_t>();
        if (n > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) return false;
        out = static_cast<std::int64_t>(n);
    } else {
        out = value.get<std::int64_t>();
        if (out < 0) return false;
    }
    return true;
}

bool read_position(const Json& value, Position& out) {
    return value.is_object() && value.contains("line") && value.contains("character") &&
           read_nonnegative_integer(value["line"], out.line) &&
           read_nonnegative_integer(value["character"], out.character);
}

bool position_before(const Position& a, const Position& b) {
    return a.line < b.line || (a.line == b.line && a.character < b.character);
}

bool position_equal(const Position& a, const Position& b) {
    return a.line == b.line && a.character == b.character;
}

bool read_range(const Json& value, Range& out) {
    if (!value.is_object() || !value.contains("start") || !value.contains("end") ||
        !read_position(value["start"], out.start) || !read_position(value["end"], out.end)) return false;
    return !position_before(out.end, out.start);
}

Json position_json(const Position& p) {
    return Json{{"line", p.line}, {"character", p.character}};
}

Json range_json(const Range& r) {
    return Json{{"start", position_json(r.start)}, {"end", position_json(r.end)}};
}

bool range_equal(const Range& a, const Range& b) {
    return position_equal(a.start, b.start) && position_equal(a.end, b.end);
}

bool range_contains(const Range& outer, const Range& inner) {
    return !position_before(inner.start, outer.start) && !position_before(outer.end, inner.end);
}

std::optional<std::int64_t> single_line_width(const Range& r) {
    if (r.start.line != r.end.line) return std::nullopt;
    return r.end.character - r.start.character;
}

std::optional<Range> map_range(const Range& input, const Range& from, const Range& to) {
    // A complete segment span has an unambiguous identity even when the target
    // span has a different extent (for example, a whole generated line mapped
    // to its source line).
    if (range_equal(input, from)) return to;

    // Partial locations are translated only on one line and only when both
    // spans prove a one-to-one UTF-16 character offset mapping.
    const auto from_width = single_line_width(from);
    const auto to_width = single_line_width(to);
    if (!from_width || !to_width || *from_width != *to_width ||
        input.start.line != from.start.line || input.end.line != from.start.line ||
        to.start.line != to.end.line || !range_contains(from, input)) return std::nullopt;

    Range mapped{{to.start.line, to.start.character + (input.start.character - from.start.character)},
                 {to.start.line, to.start.character + (input.end.character - from.start.character)}};
    return mapped;
}

struct Segment {
    std::string from_uri;
    Range from;
    std::string to_uri;
    Range to;
    std::size_t from_size{};
};

bool read_uri(const Json& value, std::string& uri) {
    if (!value.is_string()) return false;
    uri = value.get<std::string>();
    return !uri.empty() && uri.size() <= kMaxUriBytes;
}

Json result(bool mapped, const Json& location, std::string reason, const Json& provider) {
    Json out{{"schema", "cx-editor-source-location/1"}, {"mapped", mapped},
             {"reason", std::move(reason)}, {"provider", provider}};
    if (!location.is_null()) out["location"] = location;
    return out;
}

} // namespace

Json cpp2_editor_location(const Json& source_map, const Json& location, bool reverse) {
    Json provider = nullptr;
    if (source_map.is_object() && source_map.contains("provider")) {
        const auto& p = source_map["provider"];
        if (p.is_string() && p.get_ref<const std::string&>().size() <= kMaxUriBytes) provider = p;
    }

    Range input_range;
    std::string input_uri;
    if (!location.is_object() || !location.contains("uri") || !location.contains("range") ||
        !read_uri(location["uri"], input_uri) || !read_range(location["range"], input_range)) {
        return result(false, location, "invalid-location", provider);
    }
    if (!source_map.is_object() || !source_map.contains("segments") || !source_map["segments"].is_array()) {
        return result(false, location, "invalid-source-map", provider);
    }
    const auto& segments_json = source_map["segments"];
    if (segments_json.size() > kMaxSegments) return result(false, location, "segment-limit", provider);

    std::vector<Segment> segments;
    segments.reserve(segments_json.size());
    for (const auto& item : segments_json) {
        if (!item.is_object() || !item.contains("generated") || !item.contains("original") ||
            !item["generated"].is_object() || !item["original"].is_object()) {
            return result(false, location, "invalid-segment", provider);
        }
        const auto& generated = item["generated"];
        const auto& original = item["original"];
        Segment segment;
        Range generated_range, original_range;
        if (!generated.contains("uri") || !generated.contains("range") ||
            !original.contains("uri") || !original.contains("range") ||
            !read_uri(generated["uri"], segment.from_uri) ||
            !read_uri(original["uri"], segment.to_uri) ||
            !read_range(generated["range"], generated_range) ||
            !read_range(original["range"], original_range)) {
            return result(false, location, "invalid-segment", provider);
        }
        if (item.contains("kind") && (!item["kind"].is_string() ||
            (item["kind"] != "exact" && item["kind"] != "line"))) {
            return result(false, location, "invalid-segment-kind", provider);
        }
        if (reverse) {
            segment.from_uri = original["uri"].get<std::string>();
            segment.from = original_range;
            segment.to_uri = generated["uri"].get<std::string>();
            segment.to = generated_range;
        } else {
            segment.from = generated_range;
            segment.to = original_range;
        }
        segment.from_size = segments.size();
        segments.push_back(std::move(segment));
    }

    std::vector<std::pair<std::size_t, Json>> candidates;
    for (const auto& segment : segments) {
        if (segment.from_uri != input_uri || !range_contains(segment.from, input_range)) continue;
        const auto mapped_range = map_range(input_range, segment.from, segment.to);
        if (!mapped_range) continue;
        Json mapped{{"uri", segment.to_uri}, {"range", range_json(*mapped_range)}};
        candidates.emplace_back(segment.from_size, std::move(mapped));
    }
    if (candidates.empty()) return result(false, location, "no-safe-mapping", provider);

    // Any containing segment that yields a different answer makes the result
    // ambiguous, even if another segment is more specific.
    for (std::size_t i = 1; i < candidates.size(); ++i) {
        if (candidates[i].second != candidates[0].second)
            return result(false, location, "conflicting-mappings", provider);
    }

    std::size_t best_index = candidates.front().first;
    std::size_t best_extent = std::numeric_limits<std::size_t>::max();
    Json best_location = candidates.front().second;
    for (const auto& candidate : candidates) {
        const auto& segment = segments[candidate.first];
        const auto line_span = static_cast<std::uint64_t>(segment.from.end.line - segment.from.start.line);
        const auto extent = line_span > std::numeric_limits<std::size_t>::max() / 2
                                ? std::numeric_limits<std::size_t>::max()
                                : static_cast<std::size_t>(line_span * 2) +
                                  static_cast<std::size_t>(segment.from.end.character - segment.from.start.character);
        if (extent < best_extent) {
            best_extent = extent;
            best_index = candidate.first;
            best_location = candidate.second;
        }
    }
    (void)best_index;
    return result(true, best_location, "mapped", provider);
}

} // namespace cx
