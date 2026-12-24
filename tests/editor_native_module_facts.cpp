// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_native_module_facts.hpp"
#include <cassert>

using namespace cx::editor;

int main() {
    const std::uint64_t snapshot = 9;
    const string a = "export module alpha;\n";
    const string b = "import alpha;\n";
    Json documents = Json::object({
        {"file:///ws/a.cpp", Json{{"text", a}, {"version", 3}}},
        {"file:///ws/b.cpp", Json{{"text", b}, {"version", 4}}}
    });
    Json report = Json{{"schema", "cxc.editor-modules.v1"}, {"snapshot", snapshot},
        {"workspaceRoot", "file:///ws"},
        {"documents", Json::object({
            {"file:///ws/a.cpp", Json{{"version", 3}, {"sourceText", a}}},
            {"file:///ws/b.cpp", Json{{"version", 4}, {"sourceText", b}}}
        })},
        {"observations", Json::array({
            Json{{"kind", "module"}, {"name", "alpha"}, {"documentUri", "file:///ws/a.cpp"}},
            Json{{"kind", "partition"}, {"name", "alpha:part"}, {"identity", "alpha"}, {"documentUri", "file:///ws/a.cpp"}},
            Json{{"kind", "import"}, {"name", "alpha"}, {"documentUri", "file:///ws/b.cpp"}, {"start", 7}, {"end", 12}},
            Json{{"kind", "import"}, {"name", "foreign"}, {"documentUri", "file:///ws/b.cpp"}, {"start", 7}, {"end", 14}}
        })}};

    const Json facts = cxc_native_module_facts(report, documents, snapshot);
    assert(facts["modules"].size() == 2);
    assert(facts["modules"][0]["name"] == "alpha");
    assert(facts["modules"][0]["provenance"]["documentUri"] == "file:///ws/a.cpp");
    assert(facts["documents"]["file:///ws/b.cpp"]["imports"].size() == 2);
    assert(facts["documents"]["file:///ws/b.cpp"]["imports"][0]["targetIdentity"] == "alpha");
    assert(!facts["documents"]["file:///ws/b.cpp"]["imports"][1].contains("targetIdentity"));

    documents["file:///ws/b.cpp"]["version"] = 5;
    const Json stale = cxc_native_module_facts(report, documents, snapshot);
    assert(stale["modules"].empty());
    assert(!stale["limitations"].empty());
    return 0;
}
