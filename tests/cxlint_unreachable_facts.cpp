#include "cxlint_fact_import.hpp"
#include "cxlint_typed_rules.hpp"

#include <cassert>
#include <string>
#include <vector>

int main() {
    using namespace cx::lint;
    const std::string source = "void f() {\r\n  return;\r\n  dead();\r\n}\r\n";
    const std::string current = "owned.cpp";
    const auto offset = source.find("dead()");
    assert(offset != std::string::npos);

    const std::vector<TypedFact> facts{
        UnreachableSourceFact{{offset, 0}, true},
        UnreachableSourceFact{{offset, 0}, false},
        UnreachableSourceFact{{source.size() + 1, 0}, true},
        UnreachableSourceFact{{source.size(), 1}, true}
    };
    const auto direct = typed_rule_findings(source, facts);
    assert(direct.size() == 1);
    assert(direct[0].rule == "cx.control.unreachable");
    assert(direct[0].severity == Severity::warning);
    assert(direct[0].offset == offset && direct[0].length == 0);
    assert(!direct[0].edit);

    cx::Json report = cx::Json::parse(R"json({
      "schema":"cxc.gpu-stage.v1",
      "factsSchema":"cxc.lowir-facts.v1",
      "functions":[{"unreachableSource":[
        {"block":2,"instruction":0,"fileId":1,"line":3,"column":3,
         "source":"owned.cpp","columnUnit":"byte","unreachable":true},
        {"block":3,"instruction":0,"fileId":2,"line":3,"column":3,
         "source":"other.cpp","columnUnit":"byte","unreachable":true},
        {"block":4,"instruction":0,"fileId":1,"line":3,"column":3,
         "source":"owned.cpp","columnUnit":"byte","unreachable":false},
        {"block":5,"instruction":0,"fileId":1,"line":3,"column":3,
         "source":"owned.cpp","columnUnit":"byte"},
        {"block":6,"instruction":0,"fileId":1,"line":3,"column":3,
         "source":"owned.cpp","columnUnit":"character","unreachable":true}
      ]}]
    })json");
    std::vector<std::string> diagnostics;
    const auto imported = import_cxc_lowir_facts(source, current, report, diagnostics);
    assert(diagnostics.empty());
    assert(imported.size() == 1);
    assert(imported[0].rule == "cx.control.unreachable");
    assert(imported[0].offset == offset && imported[0].length == 0);
    assert(imported[0].severity == Severity::warning && !imported[0].edit);

    auto& rows = report["functions"][0]["unreachableSource"];
    rows[0]["source"] = "other.cpp";
    assert(import_cxc_lowir_facts(source, current, report, diagnostics).empty());
    rows[0]["source"] = "owned.cpp";
    rows[0]["unreachable"] = false;
    assert(import_cxc_lowir_facts(source, current, report, diagnostics).empty());
    rows[0].erase("unreachable");
    assert(import_cxc_lowir_facts(source, current, report, diagnostics).empty());
    rows[0]["unreachable"] = true;
    rows[0]["line"] = 99;
    assert(import_cxc_lowir_facts(source, current, report, diagnostics).empty());
    rows[0]["line"] = 3;
    rows[0]["column"] = 999;
    assert(import_cxc_lowir_facts(source, current, report, diagnostics).empty());
    rows[0]["column"] = 3;
    report["functions"][0].erase("unreachableSource");
    assert(import_cxc_lowir_facts(source, current, report, diagnostics).empty());

    const std::string utf8 = "// \xc3\xa9\n  dead();\n";
    report["functions"][0]["unreachableSource"] = Json::array({
        {{"block", 2u}, {"instruction", 0u}, {"fileId", 1u},
         {"source", "owned.cpp"}, {"line", 2u}, {"column", 3u},
         {"columnUnit", "byte"}, {"unreachable", true}}
    });
    const auto utf8_findings = import_cxc_lowir_facts(utf8, current, report, diagnostics);
    assert(utf8_findings.size() == 1 && utf8_findings[0].offset == utf8.find("dead()"));
    report["functions"][0]["unreachableSource"][0]["line"] = 1u;
    report["functions"][0]["unreachableSource"][0]["column"] = 5u;
    assert(import_cxc_lowir_facts(utf8, current, report, diagnostics).empty());

    const Json normalized = Json::parse(R"json({
      "format":"cx-lint-typed-facts/1",
      "facts":[{"path":"owned.cpp","kind":"unreachable-source",
                "location":{"offset":0,"length":0},"unreachable":true}]
    })json");
    const auto normalized_findings = import_typed_facts(source, current, normalized, diagnostics);
    assert(normalized_findings.size() == 1);
    assert(normalized_findings[0].rule == "cx.control.unreachable");
    assert(!normalized_findings[0].edit);
    bool registered = false;
    for (const auto& rule : rules()) {
        if (rule.id == "cx.control.unreachable") {
            registered = true;
            assert(!rule.supports_fix);
        }
    }
    assert(registered);
    assert(diagnostics.empty());
}
