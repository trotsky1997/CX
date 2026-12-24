// SPDX-License-Identifier: Apache-2.0
#include "editor_native_conversion_query.hpp"
#include <cassert>

using namespace cx;
using namespace cx::editor;

namespace {
Json pos(int character) { return Json{{"line", 0}, {"character", character}}; }
Json range(int begin, int end) { return Json{{"start", pos(begin)}, {"end", pos(end)}}; }
Json type(const char* spelling) {
    return Json{{"kind", "cx.native-type/1"}, {"spelling", spelling}};
}
Session fixture() {
    Session session;
    const string uri = "file:///example.cpp";
    // The supplementary character occupies two UTF-16 code units.
    const string text = "\xF0\x9F\x98\x80" " x";
    session.snapshot = 7;
    session.documents[uri] = {{"version", 3}, {"text", text}, {"languageId", "cpp"}};
    Json first{{"range", range(3, 4)}, {"reportUnit", "unit-a"}, {"typeId", "t1"},
        {"computed", type("int")}, {"declared", type("int")}, {"expected", type("int")}};
    Json second = first;
    second["reportUnit"] = "unit-b";
    second["conversion"] = {{"kind", "identity"}, {"typeId", "t1"}};
    session.provider_facts = {{"snapshot", 7}, {"documents", {{uri,
        {{"version", 3}, {"sourceText", text}, {"language", "cpp"},
         {"types", Json::array({first, second})}}}}}};
    return session;
}
Json request() {
    return Json{{"textDocument", {{"uri", "file:///example.cpp"}, {"version", 3}}},
        {"snapshot", 7}, {"position", pos(3)}};
}
}

int main() {
    auto session = fixture();
    const auto result = native_conversion_query(session, request());
    assert(result.at("status") == "ok");
    assert(result.at("snapshot") == 7);
    const auto& materials = result.at("materials");
    assert(materials.size() == 2);
    assert(materials.at(0).at("reportUnit") == "unit-a");
    assert(materials.at(1).at("reportUnit") == "unit-b");
    assert(materials.at(0).at("typeId") == "t1");
    assert(materials.at(0).at("computed") == type("int"));
    assert(materials.at(0).at("conversionStatus") == "unavailable");
    assert(materials.at(1).at("conversions").size() == 1);

    auto params = request();
    params.erase("position");
    params["range"] = range(3, 4);
    assert(native_conversion_query(session, params).at("materials").size() == 2);
    params = request();
    params["snapshot"] = 6;
    assert(native_conversion_query(session, params).at("status") == "stale");
    session.documents["file:///example.cpp"]["text"] = "edited";
    assert(native_conversion_query(session, request()).at("status") == "unavailable");
    session = fixture();
    session.documents["file:///example.cpp"]["version"] = 4;
    assert(native_conversion_query(session, request()).at("status") == "stale");
    session = fixture();
    session.provider_facts["snapshot"] = 6;
    assert(native_conversion_query(session, request()).at("status") == "unavailable");
    session = fixture();
    params = request();
    params["position"] = pos(1);
    bool rejected = false;
    try { (void)native_conversion_query(session, params); }
    catch (const RpcFault& fault) { rejected = fault.code == -32602; }
    assert(rejected);
}
