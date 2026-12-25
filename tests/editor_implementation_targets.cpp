// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_implementation_targets.hpp"
#include <cassert>

// Source-only tests. Link with editor_implementation_targets.cpp and the
// editor protocol/current-document utilities used by the normal LSP tests.
using namespace cx::editor;
using cx::Json;
using cx::string;

namespace {
Json identity(const char* kind, const char* id) {
    return {{"provider", "cxc"}, {"kind", kind}, {"id", id}};
}
Json position(int line, int character) {
    return {{"line", line}, {"character", character}};
}
Json range(int start, int end) {
    return {{"start", position(0, start)}, {"end", position(0, end)}};
}
Json occurrence(const char* uri, int start, int end, const Json& id) {
    return {{"uri", uri}, {"range", range(start, end)}, {"identity", id}};
}
Json relation(const Json& source, const char* method, Json targets, bool complete = true) {
    return {{"source", source}, {"method", method}, {"targets", targets}, {"complete", complete}};
}
struct Fixture {
    const string a = "file:///workspace/a.cx";
    const string b = "file:///workspace/b.cx";
    Json first = identity("entity", "f(int)");
    Json second = identity("entity", "f(string)");
    Json impl = identity("declaration", "impl-f-int");
    Json type = identity("type", "T");
    Json docs = Json::object();
    Json facts = Json::object();
    Fixture() {
        // The supplementary character occupies two UTF-16 code units.
        docs[a] = {{"version", 3}, {"text", "\xF0\x9F\x98\x80 f f"}};
        docs[b] = {{"version", 7}, {"text", "impl Type"}};
        facts["snapshot"] = 12;
        facts["documents"] = Json::object();
        for (const auto& uri : {a, b})
            facts["documents"][uri] = {{"version", docs[uri]["version"]},
                                         {"sourceText", docs[uri]["text"]}};
        facts["occurrences"] = Json::array({occurrence(a.c_str(), 3, 4, first),
                                            occurrence(a.c_str(), 5, 6, second)});
        facts["targets"] = Json::array({occurrence(b.c_str(), 0, 4, impl),
                                        occurrence(b.c_str(), 5, 9, type)});
        facts["relations"] = Json::array({
            relation(first, "implementation", Json::array({impl})),
            relation(second, "implementation", Json::array()),
            relation(first, "typeDefinition", Json::array({type}))});
    }
    NavigationTargets resolve(int character, const string& method) const {
        return resolve_navigation_targets(docs, facts, 12, a, position(0, character), method);
    }
};

void overloads_and_cross_file_targets() {
    Fixture f;
    auto implementation = f.resolve(3, "implementation");
    assert(implementation.complete && implementation.locations.size() == 1);
    assert(implementation.locations[0].at("uri") == f.b);
    assert(implementation.locations[0].at("range") == range(0, 4));
    auto other = f.resolve(5, "implementation");
    assert(other.complete && other.locations.empty());
    auto type = f.resolve(3, "typeDefinition");
    assert(type.complete && type.locations.size() == 1);
    assert(type.locations[0].at("range") == range(5, 9));
    assert(!f.resolve(5, "typeDefinition").complete);
    assert(!f.resolve(4, "implementation").complete);
}

void exact_point_occurrence() {
    Fixture f;
    // An explicit source point is useful at exactly the reported UTF-16
    // coordinate, without inventing a declaration or identifier extent.
    f.facts["occurrences"][0]["range"] = range(3,3);
    f.facts["targets"][0]["range"] = range(0,0);
    auto impl = f.resolve(3,"implementation");
    assert(impl.complete && impl.locations.size()==1);
    assert(impl.locations[0]["range"]==range(0,0));
    auto type = f.resolve(3,"typeDefinition");
    assert(type.complete && type.locations.size()==1 && type.locations[0]["range"]==range(5,9));
    assert(!f.resolve(2,"implementation").complete && !f.resolve(4,"implementation").complete);
    auto other=f.resolve(5,"implementation");
    assert(other.complete && other.locations.empty());
    f.facts["occurrences"].push_back(occurrence(f.a.c_str(),3,3,f.second));
    assert(!f.resolve(3,"implementation").complete);
}

void duplicate_relation_observations() {
    Fixture f;
    auto& relations=f.facts["relations"];
    const Json same=relations[0];
    relations.push_back(same);
    const auto impl=f.resolve(3,"implementation");
    assert(impl.complete && impl.locations.size()==1 && impl.locations[0]["range"]==range(0,4));
    // Duplicate exact identity does not relax contradictory completeness,
    // target list or additional producer metadata.
    relations.back()["complete"]=false;
    auto ambiguous=f.resolve(3,"implementation");
    assert(!ambiguous.complete && ambiguous.locations.empty());
    relations.back()=same;
    relations.back()["targets"]=Json::array({f.type});
    ambiguous=f.resolve(3,"implementation");
    assert(!ambiguous.complete && ambiguous.locations.empty());
    relations.back()=same;
    relations.back()["reportedExtra"]=true;
    ambiguous=f.resolve(3,"implementation");
    assert(!ambiguous.complete && ambiguous.locations.empty());
    const auto type=f.resolve(3,"typeDefinition");
    assert(type.complete && type.locations.size()==1 && type.locations[0]["range"]==range(5,9));
}

void current_source_bindings() {
    Fixture f;
    f.docs[f.b]["version"] = 8;
    auto stale = f.resolve(3, "implementation");
    assert(!stale.complete && stale.locations.empty());
    f.docs[f.b]["version"] = 7;
    f.docs[f.b]["text"] = "changed";
    assert(!f.resolve(3, "implementation").complete);
    f.docs.erase(f.b);
    assert(f.resolve(3, "implementation").locations.empty());
    auto old = resolve_navigation_targets(f.docs, f.facts, 13, f.a, position(0, 3), "implementation");
    assert(!old.complete && old.locations.empty());
    f.docs[f.a]["version"] = 4;
    assert(!f.resolve(3, "implementation").complete);
}

void incomplete_and_invalid_facts() {
    Fixture f;
    f.facts["relations"][0]["complete"] = false;
    auto partial = f.resolve(3, "implementation");
    assert(!partial.complete && partial.locations.size() == 1);
    f.facts["targets"][0]["range"] = range(0, 100);
    assert(f.resolve(3, "implementation").locations.empty());
    Fixture ambiguous;
    ambiguous.facts["occurrences"].push_back(occurrence(ambiguous.a.c_str(), 3, 4, ambiguous.second));
    assert(!ambiguous.resolve(3, "implementation").complete);
    Fixture duplicates;
    duplicates.facts["relations"][0]["targets"].push_back(duplicates.impl);
    assert(duplicates.resolve(3, "implementation").locations.size() == 1);
    Fixture invalid;
    assert(!invalid.resolve(1, "implementation").complete);
    assert(!invalid.resolve(3, "definition").complete);
    invalid.facts["relations"][0]["targets"] = Json::array({identity("declaration", "missing")});
    assert(!invalid.resolve(3, "implementation").complete);
}
}

int main() {
    overloads_and_cross_file_targets();
    exact_point_occurrence();
    duplicate_relation_observations();
    current_source_bindings();
    incomplete_and_invalid_facts();
}
