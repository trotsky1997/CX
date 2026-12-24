#include "../src/cxlint_analyzer_report_import.hpp"
#include "../support/cx/analyzer/context.hpp"

#include <cassert>
#include <cstdint>
#include <limits>

namespace {
using Json = nlohmann::json;
using cx::lint::import_analyzer_report;
using cx::lint::Severity;

// Context::diagnostic emits these fields through Context::analyze().
Json make_report() {
    Json report = {
        {"format", "cx-analyzer-report/1"}, {"engine", "CxAanalyzer"}, {"snapshot", 42},
        {"diagnostics", Json::array()}, {"pathReasons", Json::array()}
    };
    const auto add = [&](const char* source, std::int64_t version, std::size_t offset,
                         const char* rule, const char* severity, bool advisory, const char* id) {
        Json provenance = {{"material", "material-1"}};
        report["diagnostics"].push_back({
            {"source", source}, {"offset", offset}, {"length", 0},
            {"location", {{"offset", offset}}}, {"version", version}, {"snapshot", 42},
            {"rule", rule}, {"code", rule}, {"severity", severity}, {"message", "Analyzer observation"},
            {"provider", "CxAanalyzer"}, {"advisory", advisory}, {"reasonId", id}, {"provenance", provenance}
        });
        report["pathReasons"].push_back({
            {"id", id}, {"kind", rule}, {"source", source}, {"offset", offset},
            {"basis", {{"detail", "reported"}}}, {"feasibility", "unknown-unless-explicitly-linked"},
            {"provenance", provenance}
        });
    };
    add("owned.cpp", 7, 8, "integer-divide-by-zero", "error", false, "1");
    add("other.cpp", 7, 2, "index-range", "warning", true, "2");
    add("owned.cpp", 7, 1, "shift-count-range", "warning", true, "3");
    return report;
}

void selection_and_evidence() {
    auto report = make_report();
    report["diagnostics"].push_back(report["diagnostics"][0]);
    auto result = import_analyzer_report("owned.cpp", 7, 10, report);
    assert(result.diagnostics.empty());
    assert(result.findings.size() == 2 && result.evidence.size() == 2);
    assert(result.findings[0].offset == 1 && result.findings[0].severity == Severity::warning);
    assert(result.findings[0].rule == "shift-count-range");
    assert(result.findings[1].offset == 8 && result.findings[1].severity == Severity::error);
    assert(result.findings[1].rule == "integer-divide-by-zero");
    assert(!result.findings[0].edit && !result.findings[1].edit);
    assert(result.evidence[0].diagnostic.at("advisory") == true);
    assert(result.evidence[0].reason.at("id") == "3");
    report = nullptr;
    assert(result.evidence[1].reason.at("kind") == "integer-divide-by-zero");
}

void invalid_locations_and_versions() {
    auto report = make_report();
    auto& records = report["diagnostics"];
    records[0]["version"] = 6;
    records[2]["offset"] = -1;
    auto result = import_analyzer_report("owned.cpp", 7, 10, report);
    assert(result.findings.empty() && result.diagnostics.size() == 2);

    report = make_report();
    report["diagnostics"][0]["length"] = 3;
    report["diagnostics"][2]["offset"] = 1.5;
    result = import_analyzer_report("owned.cpp", 7, 10, report);
    assert(result.findings.empty() && result.diagnostics.size() == 2);

    report = make_report();
    report["diagnostics"][0]["offset"] = std::numeric_limits<std::uint64_t>::max();
    report["diagnostics"][2].erase("length");
    result = import_analyzer_report("owned.cpp", 7, 10, report);
    assert(result.findings.empty() && result.diagnostics.size() == 2);

    report = make_report();
    report["diagnostics"][0]["offset"] = 10;
    report["pathReasons"][0]["offset"] = 10;
    result = import_analyzer_report("owned.cpp", 7, 10, report);
    assert(result.findings.size() == 2 && result.findings[1].offset == 10);
}

void binding_and_severity() {
    auto report = make_report();
    report["diagnostics"][0]["severity"] = "fatal";
    report["diagnostics"][2]["severity"] = "note";
    auto result = import_analyzer_report("owned.cpp", 7, 10, report);
    assert(result.findings.size() == 2);
    assert(result.findings[0].severity == Severity::note);
    assert(result.findings[1].severity == Severity::error);
    assert(result.evidence[1].diagnostic.at("severity") == "fatal");

    report["pathReasons"][0]["source"] = "other.cpp";
    report["diagnostics"][2]["severity"] = "unrecognized";
    result = import_analyzer_report("owned.cpp", 7, 10, report);
    assert(result.findings.empty() && result.diagnostics.size() == 2);

    report = make_report();
    report["diagnostics"][0]["snapshot"] = 41;
    report["pathReasons"].push_back(report["pathReasons"][2]);
    result = import_analyzer_report("owned.cpp", 7, 10, report);
    assert(result.findings.empty() && result.diagnostics.size() == 2);
}

void report_validation() {
    auto report = make_report();
    auto result = import_analyzer_report("./owned.cpp", 7, 10, report);
    assert(result.findings.empty());
    report["format"] = "cx-analyzer-report/2";
    result = import_analyzer_report("owned.cpp", 7, 10, report);
    assert(result.findings.empty() && result.diagnostics.size() == 1);
    report = make_report();
    report["diagnostics"][1] = {{"source", "other.cpp"}, {"version", "invalid"}};
    result = import_analyzer_report("owned.cpp", 7, 10, report);
    assert(result.findings.size() == 2 && result.diagnostics.empty());
    result = import_analyzer_report("", 7, 10, report);
    assert(result.findings.empty() && result.diagnostics.size() == 1);
}
void actual_context_report() {
    using namespace cx::analyzer;
    const std::string text="int f(int n) { return n / 0; }\n";
    const auto directory=std::filesystem::absolute("local-analyzer-fixture");
    Context context({17,directory,{{"owned.cpp",text,4,"cpp"}}});
    const Json observation{{"kind","divide-by-zero"},{"source","owned.cpp"},{"line",1},{"column",25},{"columnUnit","byte"},
        {"instruction",2},{"width",32},{"rhs",{{"kind","literal"},{"bits",0}}}};
    Json material{{"factsSchema","cxc.lowir-facts.v1"},{"functions",Json::array({
        {{"name","f"},{"symbol",1},{"integerFaults",{{"status","computed"},{"advisory",true},{"records",Json::array({observation})}}}}
    })}};
    context.import_report(material,"explicit compiler material");
    const auto report=context.analyze();
    assert(report.at("diagnostics").size()==1);
    const auto source=report.at("diagnostics").at(0).at("source").get<std::string>();
    const auto imported=cx::lint::import_analyzer_report(source,4,text.size(),report);
    assert(imported.findings.size()==1 && imported.diagnostics.empty());
    assert(imported.findings[0].rule=="CxAanalyzer.integer-divide-by-zero" && !imported.findings[0].edit);
    assert(imported.evidence[0].reason.at("kind")==imported.findings[0].rule);
}
} // namespace

int main() {
    selection_and_evidence();
    invalid_locations_and_versions();
    binding_and_severity();
    report_validation();
    actual_context_report();
}
