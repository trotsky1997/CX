// SPDX-License-Identifier: Apache-2.0
#include "editor_dap_local_value_paging.hpp"
#include <cassert>
#include <limits>
#include <stdexcept>
#include <vector>

using namespace cx;
using namespace cx::editor;

namespace {
DapLocalVariable record(const char* name, const char* value, const char* type,
                        std::uint64_t reference, DapChildKind kind) {
    cx::debug::Variable v;
    v.name = name;
    v.value = value;
    v.type = type;
    v.variables_reference = reference;
    return {std::move(v), kind, std::nullopt};
}

void test_local_value_paging() {
    auto first = record("settings", "{2 fields}", "object", 42, DapChildKind::named);
    first.presentation_hint = Json{{"kind", "property"}, {"attributes", Json::array({"readOnly"})}};
    std::vector<DapLocalVariable> records{
        first,
        record("0", "17", "int", 0, DapChildKind::indexed),
        record("missing", "<unavailable: not captured>", "", 0, DapChildKind::named),
        record("1", "<optimized out>", "", 0, DapChildKind::indexed)
    };
    DapLocalValuePaging view(records);
    records[0].variable.value = "changed";
    records[0].presentation_hint.reset();

    const auto all = view.variables().at("variables");
    assert(all.size() == 4);
    assert(all[0].at("name") == "settings");
    assert(all[0].at("value") == "{2 fields}");
    assert(all[0].at("type") == "object");
    assert(all[0].at("variablesReference") == 42);
    assert(all[0].at("presentationHint") == *first.presentation_hint);
    assert(all[1].at("name") == "0");
    assert(all[2].at("value") == "<unavailable: not captured>");
    assert(!all[2].contains("type"));
    assert(all[2].at("variablesReference") == 0);
    assert(all[3].at("value") == "<optimized out>");

    const auto named = view.variables("named", 1, 1).at("variables");
    assert(named.size() == 1 && named[0].at("name") == "missing");
    const auto indexed = view.variables("indexed", 1, 0).at("variables");
    assert(indexed.size() == 1 && indexed[0].at("name") == "1");
    const auto mixed = view.variables("", 1, 2).at("variables");
    assert(mixed.size() == 2 && mixed[0].at("name") == "0" && mixed[1].at("name") == "missing");
    assert(view.variables("named", 0, 1).at("variables")[0].at("variablesReference") == 42);
    assert(view.variables("", 4, 1).at("variables").empty());
    assert(view.variables("indexed", std::numeric_limits<std::int64_t>::max(), 0).at("variables").empty());
    assert(view.variables("", 3, std::numeric_limits<std::int64_t>::max()).at("variables").size() == 1);
    std::vector<DapLocalVariable> invalid_hints;
    for (const Json& hint : {Json(nullptr), Json("property"), Json::array({"readOnly"}), Json(7)}) {
        auto child = record("badHint", "7", "int", 0, DapChildKind::named);
        child.presentation_hint.emplace(hint);
        const auto direct = dap_local_variable_json(child);
        assert(!direct.contains("presentationHint") && direct["value"] == "7");
        invalid_hints.push_back(std::move(child));
    }
    auto valid_hint = record("goodHint", "8", "int", 0, DapChildKind::named);
    valid_hint.presentation_hint.emplace(Json{{"kind", "property"}});
    invalid_hints.push_back(std::move(valid_hint));
    const auto hint_page = DapLocalValuePaging(invalid_hints).variables("named", 0, 0)["variables"];
    assert(hint_page.size() == 5);
    for (std::size_t i = 0; i < 4; ++i) assert(!hint_page[i].contains("presentationHint"));
    assert(hint_page[4]["presentationHint"]["kind"] == "property");

    DapLocalValuePaging empty({});
    assert(empty.variables().at("variables").empty());

    bool invalid_filter = false, negative_start = false, negative_count = false;
    try { view.variables("other"); } catch (const std::invalid_argument&) { invalid_filter = true; }
    try { view.variables("", -1, 0); } catch (const std::invalid_argument&) { negative_start = true; }
    try { view.variables("", 0, -1); } catch (const std::invalid_argument&) { negative_count = true; }
    assert(invalid_filter && negative_start && negative_count);
}
} // namespace

int main() {
    test_local_value_paging();
}
