// SPDX-License-Identifier: Apache-2.0
#include "coff_ctu_links.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <tuple>
#include <vector>

namespace cx::analyzer {
namespace {

using NativeId = std::pair<std::uint32_t, std::uint32_t>;

[[noreturn]] void invalid(const std::string& message) {
    throw Error("invalid-coff-ctu-links", message);
}

const Json& field(const Json& value, const char* key) {
    if (!value.is_object() || !value.contains(key))
        invalid(std::string("Missing field: ") + key);
    return value.at(key);
}

std::uint64_t natural(const Json& value, const std::string& label) {
    if (value.is_number_unsigned()) return value.get<std::uint64_t>();
    if (value.is_number_integer()) {
        const auto n = value.get<std::int64_t>();
        if (n >= 0) return static_cast<std::uint64_t>(n);
    }
    invalid(label + " must be an unsigned integer");
}

std::uint32_t u32(const Json& value, const std::string& label) {
    const auto n = natural(value, label);
    if (n > std::numeric_limits<std::uint32_t>::max()) invalid(label + " exceeds uint32");
    return static_cast<std::uint32_t>(n);
}

std::string string_field(const Json& value, const char* key) {
    const auto& v = field(value, key);
    if (!v.is_string() || v.get_ref<const std::string&>().empty())
        invalid(std::string(key) + " must be a nonempty string");
    return v.get<std::string>();
}

NativeId native_id(const Json& value, const char* symbol_key) {
    return {u32(field(value, "object"), "object"),
            u32(field(value, symbol_key), symbol_key)};
}

bool strong_binding(const Json& binding) {
    return binding == "strong";
}

bool undefined_section(const Json& section) {
    return section.is_number_integer() && section == 0;
}

bool defined_section(const Json& section) {
    // Positive COFF section numbers denote definitions. Negative special
    // section numbers do not identify an ordinary section definition.
    return section.is_number_integer() && section > 0;
}

struct Mapping {
    std::string material;
    std::uint64_t symbol;
    NativeId native;
};

struct Candidate {
    std::string name;
    NativeId native;
    Json section;
    Json binding;
    bool weak;
};

struct Resolution {
    std::string state;
    Json selected;
    Json conflicting;
};

Json program_symbol(const Mapping& m) {
    return Json{{"materialId", m.material}, {"symbol", m.symbol}};
}

Json native_identity(const Candidate& c) {
    return Json{{"object", c.native.first}, {"symbol", c.native.second},
                {"section", c.section}};
}

} // namespace

Json compose_coff_ctu_links(const Json& request) {
    std::uint64_t limit = 65536;
    if (request.is_object() && request.contains("maxRecords")) {
        limit = natural(request.at("maxRecords"), "maxRecords");
        if (!limit) invalid("maxRecords must be positive");
    }
    const auto& report = field(request, "linkReport");
    if (field(report, "schema") != "cxc.gpu-stage.v1" ||
        field(report, "stage") != "coff-link-symbols" || field(report, "ok") != true)
        invalid("Expected a successful CXC coff-link-symbols report");
    const auto& device = field(report, "device");
    if (device != "cpu" && device != "gpu") invalid("Invalid report device");

    const auto& objects = field(report, "objects");
    const auto& candidates = field(report, "candidates");
    const auto& resolutions = field(report, "resolutions");
    const auto& mappings = field(request, "mappings");
    std::uint64_t records = 0;
    for (const Json* array : {&objects, &candidates, &resolutions, &mappings}) {
        if (!array->is_array()) invalid("objects, candidates, resolutions and mappings must be arrays");
        if (array->size() > limit - records)
            throw Error("coff-ctu-record-limit", "COFF CTU input exceeds maxRecords");
        records += array->size();
    }
    for (const auto& object : objects)
        if (!object.is_string() || object.get_ref<const std::string&>().empty())
            invalid("Object paths must be nonempty strings");

    std::map<NativeId, Candidate> by_native;
    std::map<std::string, std::vector<NativeId>> by_name;
    for (const auto& item : candidates) {
        Candidate c;
        c.name = string_field(item, "name");
        c.native = native_id(item, "symbol");
        if (c.native.first >= objects.size()) invalid("Candidate object index is out of range");
        c.section = field(item, "section");
        if (!c.section.is_number_integer()) invalid("Candidate section must be an integer");
        c.binding = field(item, "binding");
        if (!c.binding.is_string()) invalid("Candidate binding must be a string");
        const auto& weak = field(item, "weakReference");
        if (!weak.is_boolean()) invalid("weakReference must be boolean");
        c.weak = weak.get<bool>();
        if (!by_native.emplace(c.native, c).second)
            invalid("Duplicate candidate object/symbol identity");
        by_name[c.name].push_back(c.native);
    }

    std::map<std::string, std::vector<Resolution>> by_resolution;
    for (const auto& item : resolutions) {
        Resolution r;
        const auto name = string_field(item, "name");
        r.state = string_field(item, "state");
        r.selected = field(item, "selected");
        r.conflicting = field(item, "conflicting");
        for (const Json* identity : {&r.selected, &r.conflicting}) {
            if (identity->is_null()) continue;
            (void)native_id(*identity, "symbol");
            if (!field(*identity, "section").is_number_integer())
                invalid("Resolution section must be an integer");
        }
        by_resolution[name].push_back(std::move(r));
    }

    std::map<NativeId, Mapping> by_mapping;
    std::map<std::pair<std::string, std::uint64_t>, NativeId> by_program;
    for (const auto& item : mappings) {
        Mapping m{string_field(item, "materialId"), natural(field(item, "symbol"), "symbol"),
                  native_id(item, "nativeSymbol")};
        if (m.native.first >= objects.size()) invalid("Mapping object index is out of range");
        if (!by_mapping.emplace(m.native, m).second)
            invalid("Duplicate mapping for native object/symbol identity");
        if (!by_program.emplace(std::make_pair(m.material, m.symbol), m.native).second)
            invalid("Ambiguous mapping for materialId/symbol identity");
    }

    Json edges = Json::array();
    Json unresolved = Json::array();
    // Ordered native identities make output independent of input array order.
    for (const auto& entry : by_native) {
        const Candidate& source = entry.second;
        if (!undefined_section(source.section) || source.binding != "undefined") continue;
        const auto source_mapping = by_mapping.find(source.native);
        if (source_mapping == by_mapping.end()) {
            unresolved.push_back({{"name",source.name},{"nativeFrom",native_identity(source)},
                                  {"reason","missing-source-mapping"}});
            continue;
        }
        Json record{{"name", source.name}, {"nativeFrom", native_identity(source)},
                    {"from", program_symbol(source_mapping->second)}};
        std::string reason;
        const Candidate* target = nullptr;
        const auto found = by_resolution.find(source.name);
        if (source.weak) reason = "weak-reference";
        else if (found == by_resolution.end()) reason = "missing-resolution";
        else if (found->second.size() != 1) reason = "ambiguous-resolution";
        else {
            const auto& r = found->second.front();
            if (!r.conflicting.is_null() || r.state == "conflict" || r.state == "conflicting")
                reason = "conflict";
            else if (r.selected.is_null()) reason = "missing-selected";
            else if (r.state != "strong")
                reason = "not-strong-resolution";
            else {
                const auto selected = native_id(r.selected, "symbol");
                const auto it = by_native.find(selected);
                if (it == by_native.end()) reason = "missing-selected-candidate";
                else if (it->second.name != source.name || it->second.section != r.selected.at("section"))
                    reason = "selected-identity-mismatch";
                else if (!defined_section(it->second.section) || it->second.weak ||
                         !strong_binding(it->second.binding))
                    reason = "selected-not-strong-definition";
                else if (std::count_if(by_name.at(source.name).begin(), by_name.at(source.name).end(),
                         [&](const NativeId& id) {
                             const auto& c = by_native.at(id);
                             return defined_section(c.section) && !c.weak && strong_binding(c.binding);
                         }) != 1)
                    reason = "ambiguous-strong-definition";
                else target = &it->second;
            }
        }
        if (target) {
            const auto mapping = by_mapping.find(target->native);
            if (mapping == by_mapping.end()) reason = "missing-target-mapping";
            else {
                record["to"] = program_symbol(mapping->second);
                record["nativeTo"] = native_identity(*target);
                edges.push_back(std::move(record));
                continue;
            }
        }
        record["reason"] = reason;
        unresolved.push_back(std::move(record));
    }
    return Json{{"format", "cx-analyzer-coff-ctu-links/1"},
                {"status", unresolved.empty() ? "complete" : "partial"},
                {"device", device}, {"scope", "explicit-native-object-symbol-mappings"},
                {"linkEdges", std::move(edges)}, {"unresolved", std::move(unresolved)}};
}

} // namespace cx::analyzer
