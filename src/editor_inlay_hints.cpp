// SPDX-License-Identifier: Apache-2.0
#include "editor_inlay_hints.hpp"
#include "editor_current.hpp"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <vector>

namespace cx::editor {
namespace {
using Point = std::pair<std::uint32_t, std::uint32_t>;

bool read_uinteger(const Json& value, std::uint32_t& result) {
    if (!value.is_number_integer()) return false;
    if (value.is_number_unsigned()) {
        const auto n = value.get<std::uint64_t>();
        if (n > 2147483647u) return false;
        result = static_cast<std::uint32_t>(n);
    } else {
        const auto n = value.get<std::int64_t>();
        if (n < 0 || n > 2147483647) return false;
        result = static_cast<std::uint32_t>(n);
    }
    return true;
}

bool read_point(const Json& value, Point& point) {
    return value.is_object() && value.contains("line") && value.contains("character") &&
        read_uinteger(value.at("line"), point.first) &&
        read_uinteger(value.at("character"), point.second);
}

bool read_range(const Json& value, Point& start, Point& end) {
    return value.is_object() && value.contains("start") && value.contains("end") &&
        read_point(value.at("start"), start) && read_point(value.at("end"), end) && start <= end;
}

Json write_point(Point point) {
    return Json{{"line", point.first}, {"character", point.second}};
}

// Compute the addressable UTF-16 length of each line, including the final
// empty line after a line ending. CRLF is one line ending.
std::vector<std::uint32_t> line_lengths(const string& text) {
    std::vector<std::uint32_t> lengths(1, 0);
    for (std::size_t i = 0; i < text.size();) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c == '\r' || c == '\n') {
            if (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ++i;
            ++i;
            lengths.push_back(0);
            continue;
        }
        std::size_t width = 1;
        if (c >= 0xc2 && c <= 0xdf) width = 2;
        else if (c >= 0xe0 && c <= 0xef) width = 3;
        else if (c >= 0xf0 && c <= 0xf4) width = 4;
        if (width > text.size() - i) width = 1;
        for (std::size_t j = 1; j < width; ++j) {
            if ((static_cast<unsigned char>(text[i + j]) & 0xc0) != 0x80) {
                width = 1;
                break;
            }
        }
        const std::uint32_t units = width == 4 ? 2 : 1;
        if (lengths.back() <= 2147483647u - units) lengths.back() += units;
        i += width;
    }
    return lengths;
}

Point clamp_point(Point point, const std::vector<std::uint32_t>& lengths) {
    if (point.first >= lengths.size())
        return {static_cast<std::uint32_t>(lengths.size() - 1), lengths.back()};
    point.second = (std::min)(point.second, lengths[point.first]);
    return point;
}

string fact_string(const Json& value, const char* key) {
    if (!value.is_object() || !value.contains(key) || !value.at(key).is_string()) return {};
    return value.at(key).get<string>();
}

bool fact_range(const Json& value, Point& start, Point& end,
                const std::vector<std::uint32_t>& lengths, const string& text) {
    if (!value.is_object() || !value.contains("range") || !read_range(value.at("range"), start, end))
        return false;
    if (clamp_point(start, lengths) != start || clamp_point(end, lengths) != end) return false;
    try {
        for (const auto& p : {start, end}) {
            const auto point = write_point(p);
            if (offset_position(text, position_offset(text, point)) != point) return false;
        }
        return true;
    } catch (const std::exception&) { return false; }
}

bool supports_tooltip_resolve(const Json& capabilities) {
    const Json* node = &capabilities;
    for (const auto* key : {"textDocument", "inlayHint", "resolveSupport", "properties"}) {
        if (!node->is_object() || !node->contains(key)) return false;
        node = &node->at(key);
    }
    if (!node->is_array()) return false;
    for (const auto& property : *node)
        if (property.is_string() && property == "tooltip") return true;
    return false;
}

bool exact_inlay_observation(const Session& session, const Json& document, const Json* facts) {
    if (!facts || !facts->contains("sourceText") || !facts->at("sourceText").is_string() ||
        facts->at("sourceText") != document.at("text") ||
        !facts->contains("version") || !facts->at("version").is_number_integer() ||
        !document.at("version").is_number_integer() ||
        facts->at("version") != document.at("version") ||
        !session.provider_facts.contains("snapshot")) return false;
    const auto& generation = session.provider_facts.at("snapshot");
    return generation.is_number_integer() && generation == session.snapshot;
}

string hint_tooltip(const Json& hint) {
    if (hint.contains("tooltip") && hint.at("tooltip").is_string())
        return hint.at("tooltip").get<string>();
    const auto label = fact_string(hint, "label");
    if (hint.at("kind") == 1 && label.size() > 2 && label.substr(0, 2) == ": ")
        return "Deduced type: " + label.substr(2);
    if (hint.at("kind") == 2 && !label.empty() && label.back() == ':')
        return "Parameter: " + label.substr(0, label.size() - 1);
    return {};
}
} // namespace

Json prepare_inlay_hints(const Json& document, const Json& facts, const Json& range,
                         std::size_t limit) {
    Json result = Json::array();
    Point first, last;
    if (!read_range(range, first, last)) throw RpcFault(-32602, "A valid range is required");
    if (!document.is_object() || !document.contains("text") || !document.at("text").is_string() ||
        !facts.is_object() || limit == 0) return result;
    if (document.contains("version") && facts.contains("version") && document.at("version") != facts.at("version")) return result;
    const auto& text = document.at("text").get_ref<const string&>();
    const auto lengths = line_lengths(text);
    first = clamp_point(first, lengths);
    last = clamp_point(last, lengths);
    if (first >= last) return result;

    std::map<string, std::size_t> seen;
    auto add = [&](Point point, const string& label, int kind) -> std::optional<std::size_t> {
        if (point < first || point >= last || label.empty()) return std::nullopt;
        const auto key = write_point(point).dump() + ":" + std::to_string(kind) + ":" + label;
        const auto existing = seen.find(key);
        if (existing != seen.end()) return existing->second;
        if (result.size() >= limit) return std::nullopt;
        const auto index = result.size();
        seen.emplace(key, index);
        result.push_back(Json{{"position", write_point(point)}, {"label", label}, {"kind", kind}});
        return index;
    };
    auto add_type = [&](const Json& entry, bool allow_explicit_point = false) {
        Point start, end;
        const auto type = fact_string(entry, "type");
        if (type.empty() || !fact_range(entry, start, end, lengths, text)) return;
        const bool explicit_point = allow_explicit_point && start == end &&
            entry.contains("inlayPoint") && entry.at("inlayPoint").is_boolean() && entry.at("inlayPoint") == true &&
            document.contains("version") && document.at("version").is_number_integer() &&
            facts.contains("version") && facts.at("version").is_number_integer() &&
            facts.at("version") == document.at("version") &&
            facts.contains("sourceText") && facts.at("sourceText") == document.at("text");
        if (start < end || explicit_point) add(end, ": " + type, 1);
    };
    if (facts.contains("autoTypes") && facts.at("autoTypes").is_array()) {
        for (const auto& entry : facts.at("autoTypes")) {
            if (result.size() >= limit) break;
            add_type(entry, true);
        }
    }
    if (facts.contains("types") && facts.at("types").is_array()) {
        for (const auto& entry : facts.at("types")) {
            // An explicit observation can enrich a retained duplicate even
            // after the display count limit prevents new hints.
            if (fact_string(entry, "kind") == "auto") add_type(entry);
            if (entry.is_object() && entry.contains("computed") && entry.at("computed").is_object()) {
                const auto& type = entry.at("computed");
                auto spelling = fact_string(type, "cppSpelling");
                if (spelling.empty()) spelling = fact_string(type, "spelling");
                Point start, end;
                if (fact_string(type, "kind") == "cx.native-type/1" && !spelling.empty() &&
                    fact_range(entry, start, end, lengths, text) && start < end) {
                    const auto index = add(end, ": " + spelling, 1);
                    if (!index) continue;
                    auto& hint = result.at(*index);
                    // Preserve the first explicit provider observation.
                    if (hint.contains("tooltip")) continue;
                    hint["paddingLeft"] = true;
                    const auto provider = fact_string(type, "provider");
                    hint["tooltip"] = "Explicit " + (provider.empty() ? string("provider") : provider) + " type observation";
                    hint["data"] = {{"provider", provider}, {"version", document.value("version", Json{})},
                        {"origin", fact_string(type, "origin")}};
                }
            }
        }
    }
    if (facts.contains("calls") && facts.at("calls").is_array()) {
        for (const auto& call : facts.at("calls")) {
            if (result.size() >= limit) break;
            if (!call.is_object() || !call.contains("arguments") || !call.at("arguments").is_array()) continue;
            for (const auto& arg : call.at("arguments")) {
                if (result.size() >= limit) break;
                Point start, end;
                if (!fact_range(arg, start, end, lengths, text) || start >= end) continue;
                auto name = fact_string(arg, "parameterName");
                if (name.empty() && arg.contains("parameterIndex") && call.contains("parameters") &&
                    call.at("parameters").is_array()) {
                    std::uint32_t index;
                    if (read_uinteger(arg.at("parameterIndex"), index) && index < call.at("parameters").size())
                        name = fact_string(call.at("parameters").at(index), "name");
                }
                if (!name.empty()) add(start, name + ":", 2);
            }
        }
    }
    std::stable_sort(result.begin(), result.end(), [](const Json& a, const Json& b) {
        Point x, y;
        read_point(a.at("position"), x);
        read_point(b.at("position"), y);
        return x < y;
    });
    return result;
}

Json adapt_inlay_hints(const Json& hints, const Json& capabilities) {
    (void)capabilities;
    return hints.is_array() ? hints : Json::array();
}

Json inlay_hints(Session& session, const Json& params, std::size_t limit) {
    string uri;
    const auto& document = current_editor_document(session, params, uri);
    if (!params.contains("range")) throw RpcFault(-32602, "A valid range is required");
    const auto* facts = current_editor_provider_document(session, uri);
    const Json empty = Json::object();
    auto hints = prepare_inlay_hints(document, facts ? *facts : empty, params.at("range"), limit);
    if (supports_tooltip_resolve(session.client_capabilities) && exact_inlay_observation(session, document, facts)) {
        for (auto& hint : hints) {
            if (hint_tooltip(hint).empty()) continue;
            hint.erase("tooltip");
            hint["data"] = {{"uri", uri}, {"snapshot", session.snapshot}, {"version", document.at("version")}};
        }
    }
    return adapt_inlay_hints(hints, session.client_capabilities);
}

Json resolve_inlay_hint(Session& session, const Json& hint) {
    if (!hint.is_object() || !hint.contains("position") || !hint.contains("label") ||
        !hint.at("label").is_string() || hint.at("label").get<string>().empty() ||
        !hint.contains("kind") || !hint.contains("data") || !hint.at("data").is_object())
        throw RpcFault(-32602, "Invalid inlay hint");
    Point point;
    std::uint32_t kind, version;
    const auto& data = hint.at("data");
    if (!read_point(hint.at("position"), point) || !read_uinteger(hint.at("kind"), kind) ||
        (kind != 1 && kind != 2) || !data.contains("uri") || !data.at("uri").is_string() ||
        data.at("uri").get<string>().empty() || !data.contains("version") ||
        !read_uinteger(data.at("version"), version) || !data.contains("snapshot") ||
        !data.at("snapshot").is_number_integer())
        throw RpcFault(-32602, "Invalid inlay hint data");
    const auto& snapshot = data.at("snapshot");
    if (!snapshot.is_number_unsigned() && snapshot.get<std::int64_t>() < 0)
        throw RpcFault(-32602, "Invalid inlay hint snapshot");
    const auto uri = document_uri_key(data.at("uri").get<string>());
    const auto* document = editor_document(session.documents, uri);
    if (!document || !document->is_object() || !document->contains("version") ||
        document->at("version") != data.at("version") || snapshot != session.snapshot)
        throw RpcFault(-32801, "The inlay hint document is stale or absent");
    const auto* facts = current_editor_provider_document(session, uri);
    if (!exact_inlay_observation(session, *document, facts))
        throw RpcFault(-32801, "The inlay hint facts are stale, absent or unbound");

    // Recreate hints from the current facts at this position. The data supplied
    // by the client only identifies the document and its generation.
    Point end = point.second < 2147483647u ? Point{point.first, point.second + 1} :
        Point{point.first + 1, 0};
    // A hint at the end of a non-final line is a real position. The
    // same-line upper bound would clamp back to the hint itself, creating
    // an empty half-open range; use the following line's start instead.
    if (document->contains("text") && document->at("text").is_string()) {
        const auto lengths = line_lengths(document->at("text").get_ref<const string&>());
        if (point.first < 2147483647u && static_cast<std::size_t>(point.first) + 1 < lengths.size() &&
            point.second == lengths[point.first])
            end = {point.first + 1, 0};
    }
    const Json range{{"start", write_point(point)}, {"end", write_point(end)}};
    const auto candidates = prepare_inlay_hints(*document, *facts, range, (std::numeric_limits<std::size_t>::max)());
    for (auto candidate : candidates) {
        if (candidate.at("position") != hint.at("position") || candidate.at("label") != hint.at("label") ||
            candidate.at("kind") != hint.at("kind")) continue;
        const auto tooltip = hint_tooltip(candidate);
        if (tooltip.empty()) break;
        candidate["tooltip"] = tooltip;
        candidate["data"] = {{"uri", uri}, {"snapshot", session.snapshot}, {"version", document->at("version")}};
        return candidate;
    }
    throw RpcFault(-32602, "Inlay hint does not match current facts");
}
} // namespace cx::editor
