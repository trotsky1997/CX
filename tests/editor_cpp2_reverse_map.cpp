// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_cpp2_reverse_map.hpp"
#include <cassert>

using namespace cx;
using namespace cx::editor;

namespace {
Json range(int begin, int end) {
    return {{"start", {{"line", 0}, {"character", begin}}},
            {"end", {{"line", 0}, {"character", end}}}};
}
Json mapping(const string& original, const Json& original_range,
             const string& generated, const Json& generated_range) {
    return {{"originalUri", original}, {"originalRange", original_range},
            {"generatedUri", generated}, {"generatedRange", generated_range}};
}
void add_document(Session& session, const string& uri, const string& text, int version) {
    session.documents[uri] = {{"uri", uri}, {"text", text}, {"version", version}};
    session.provider_facts["documents"][uri] = {{"sourceText", text}, {"version", version}};
}
}

int main() {
    const string original = "file:///original.cpp2", other = "file:///other.cpp2";
    const string generated = "file:///generated.cpp", second = "file:///second.cpp";
    Session session;
    session.snapshot = 7;
    session.provider_facts["snapshot"] = 7;
    add_document(session, original, "abc", 1);
    add_document(session, other, "abc", 1);
    add_document(session, generated, "abc abc", 2);
    add_document(session, second, "abc", 3);
    const auto first = mapping(original, range(0, 3), generated, range(0, 3));
    session.provider_facts["sourceMaps"] = Json::array({first,
        mapping(original, range(0, 3), generated, range(4, 7)),
        mapping(original, range(0, 3), second, range(0, 3)), first});

    session.facts["sourceMaps"] = Json::array({first});
    auto ordinary = cxlsp_location(session, {{"uri", original}, {"range", range(0,3)}});
    assert(ordinary && ordinary->at("uri") == original);
    auto projected = cxlsp_location(session, {{"uri", generated}, {"range", range(0,3)}});
    assert(projected && projected->at("uri") == original && projected->at("range") == range(0,3));
    (*projected)["uri"] = other;
    assert(cxlsp_location(session, {{"uri", generated}, {"range", range(0,3)}})->at("uri") == original);
    assert(!cxlsp_location(session, {{"uri", generated}, {"range", range(4,7)}}));
    assert(!cxlsp_location(session, Json::object()));

    auto result = cpp2_reverse_map(session, original, range(0, 3), 7);
    assert(result.status == Cpp2ReverseMapStatus::current);
    assert(result.locations.size() == 3);
    assert(result.locations[0].at("uri") == generated);
    assert(result.locations[1].at("range") == range(4, 7));
    assert(cpp2_reverse_map(session, original, range(1, 2)).status == Cpp2ReverseMapStatus::unsupported);
    assert(cpp2_reverse_map(session, original, range(0, 4)).status == Cpp2ReverseMapStatus::unsupported);

    session.provider_facts["sourceMaps"].push_back(mapping(other, range(0, 3), generated, range(0, 3)));
    result = cpp2_reverse_map(session, original, range(0, 3));
    assert(result.status == Cpp2ReverseMapStatus::ambiguous && result.locations.size() == 3);
    session.provider_facts["sourceMaps"].erase(session.provider_facts["sourceMaps"].end() - 1);

    session.documents[generated]["version"] = 3;
    result = cpp2_reverse_map(session, original, range(0, 3));
    assert(result.status == Cpp2ReverseMapStatus::stale && result.locations.size() == 1);
    session.documents[generated]["version"] = 2;
    session.documents[generated]["text"] = "changed";
    assert(cpp2_reverse_map(session, original, range(0, 3)).status == Cpp2ReverseMapStatus::stale);
    session.documents[generated]["text"] = "abc abc";
    session.documents[original]["version"] = 2;
    assert(cpp2_reverse_map(session, original, range(0, 3)).status == Cpp2ReverseMapStatus::stale);
    session.documents[original]["version"] = 1;
    assert(cpp2_reverse_map(session, original, range(0, 3), 6).status == Cpp2ReverseMapStatus::stale);
    session.snapshot = 8;
    assert(cpp2_reverse_map(session, original, range(0, 3)).status == Cpp2ReverseMapStatus::stale);
    session.snapshot = 7;
    session.provider_facts.erase("sourceMaps");
    assert(cpp2_reverse_map(session, original, range(0, 3)).status == Cpp2ReverseMapStatus::unsupported);
}
