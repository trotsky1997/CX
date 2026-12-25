// SPDX-License-Identifier: Apache-2.0
#include "editor_type_occurrence_source_range_fixture.hpp"
#include <cassert>

using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;

int main() {
    TypeOccurrenceSourceRangeFixture f;
    auto params = f.query();
    const auto whole = native_type_occurrences(f.session, params);
    assert(whole["total"] == 3 && !whole["scope"].contains("sourceRange"));
    auto selected = [&](int begin, int end) {
        params["sourceRange"] = f.range(begin, end);
        auto result = native_type_occurrences(f.session, params);
        assert(result["scope"]["sourceUri"] == f.uri && result["scope"]["sourceRange"] == params["sourceRange"]);
        return result;
    };
    assert(selected(3,7)["total"] == 0);
    assert(selected(7,7)["occurrences"][0]["range"] == f.range(7,10));
    assert(selected(10,10)["total"] == 0);
    assert(selected(13,15)["occurrences"][0]["range"] == f.range(14,14));
    assert(selected(14,14)["total"] == 1);
    assert(selected(10,14)["total"] == 0);
    auto invalid = [&](Json request) {
        bool rejected = false;
        try { (void)native_type_occurrences(f.session, request); }
        catch (const RpcFault& fault) { rejected = fault.code == -32602; }
        assert(rejected);
    };
    params["sourceRange"] = f.range(8,7); invalid(params);
    params["sourceRange"] = f.range(0,21); invalid(params);
    params["sourceRange"] = f.range(0,3); params.erase("uri"); invalid(params);
    params = f.query();
    f.session.facts["sourceMaps"] = Json::array({{{"generatedUri", f.uri}, {"generatedRange", f.range(0,19)},
        {"originalUri", "file:///original.cpp2"}, {"originalRange", f.range(10,29)}}});
    const auto mapped = selected(7,8);
    assert(mapped["total"] == 1 && mapped["occurrences"][0]["uri"] == "file:///original.cpp2");
    assert(mapped["occurrences"][0]["range"] == f.range(17,20));
}
