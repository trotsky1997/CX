#include "cxlint_return_pointer_origin.hpp"

#include <cassert>
#include <string>
#include <vector>

namespace {

using cx::lint::Finding;
using cx::lint::ReturnPointerOriginEntry;
using cx::lint::ReturnPointerOriginKind;
using cx::lint::ReturnPointerOriginsReport;
using cx::lint::ReturnPointerSourcePoint;
using cx::lint::Severity;
using cx::lint::return_pointer_origin_findings;
using cx::lint::return_pointer_origin_rule_id;

void test_positive_local_slot_projects_exact_source_point() {
    const std::string source =
        "int* f() {\r\n"
        "    int x = 1;\r\n"
        "    return &x;\r\n"
        "}\r\n";

    ReturnPointerOriginsReport report;
    report.source = "src\\example.cx";
    report.entries.push_back(ReturnPointerOriginEntry{
        .source = std::nullopt,
        .point = ReturnPointerSourcePoint{3, 5},
        .origins = {ReturnPointerOriginKind::local_slot},
        .has_unknown_ambiguity = false,
        .function_name = "f",
        .slot_name = "x",
    });

    const std::vector<Finding> findings =
        return_pointer_origin_findings(source, "./src/example.cx", report);

    assert(findings.size() == 1);
    assert(findings[0].rule == return_pointer_origin_rule_id);
    assert(findings[0].severity == Severity::warning);
    assert(findings[0].offset == source.find("return &x;"));
    assert(findings[0].length == 0);
    assert(!findings[0].edit.has_value());
}

void test_mixed_local_and_non_local_without_unknown_warns() {
    const std::string source = "int* pick() {\n    return p;\n}\n";

    ReturnPointerOriginsReport report;
    report.source = "src/pick.cx";
    report.entries.push_back(ReturnPointerOriginEntry{
        .source = "src/pick.cx",
        .point = ReturnPointerSourcePoint{2, 5},
        .origins = {ReturnPointerOriginKind::non_local, ReturnPointerOriginKind::local_slot},
        .has_unknown_ambiguity = false,
    });

    const std::vector<Finding> findings =
        return_pointer_origin_findings(source, "src/pick.cx", report);
    assert(findings.size() == 1);
    assert(findings[0].rule == return_pointer_origin_rule_id);
    assert(findings[0].offset == source.find("return p;"));
}

void test_unknown_ambiguity_suppresses_warning() {
    const std::string source = "int* g() {\n    return p;\n}\n";

    ReturnPointerOriginsReport report;
    report.source = "src/g.cx";
    report.entries.push_back(ReturnPointerOriginEntry{
        .point = ReturnPointerSourcePoint{2, 5},
        .origins = {ReturnPointerOriginKind::local_slot, ReturnPointerOriginKind::unknown},
        .has_unknown_ambiguity = false,
    });
    report.entries.push_back(ReturnPointerOriginEntry{
        .point = ReturnPointerSourcePoint{2, 5},
        .origins = {ReturnPointerOriginKind::local_slot},
        .has_unknown_ambiguity = true,
    });
    report.entries.push_back(ReturnPointerOriginEntry{
        .point = ReturnPointerSourcePoint{2, 5},
        .origins = {ReturnPointerOriginKind::unknown},
        .has_unknown_ambiguity = false,
    });

    const std::vector<Finding> findings =
        return_pointer_origin_findings(source, "src/g.cx", report);
    assert(findings.empty());
}

void test_does_not_infer_from_names() {
    const std::string source =
        "int* return_local_addr() {\n"
        "    int* local_slot_ptr = global_buf;\n"
        "    return local_slot_ptr;\n"
        "}\n";

    ReturnPointerOriginsReport non_local_report;
    non_local_report.source = "src/names.cx";
    non_local_report.entries.push_back(ReturnPointerOriginEntry{
        .point = ReturnPointerSourcePoint{3, 5},
        .origins = {ReturnPointerOriginKind::non_local},
        .has_unknown_ambiguity = false,
        .function_name = "return_local_addr",
        .slot_name = "local_slot_ptr",
    });
    non_local_report.entries.push_back(ReturnPointerOriginEntry{
        .point = ReturnPointerSourcePoint{3, 5},
        .origins = {},
        .has_unknown_ambiguity = false,
        .function_name = "return_local_addr",
        .slot_name = "local_slot",
    });
    assert(return_pointer_origin_findings(source, "src/names.cx", non_local_report).empty());

    ReturnPointerOriginsReport positive_report;
    positive_report.source = "src/names.cx";
    positive_report.entries.push_back(ReturnPointerOriginEntry{
        .point = ReturnPointerSourcePoint{3, 5},
        .origins = {ReturnPointerOriginKind::local_slot},
        .has_unknown_ambiguity = false,
        .function_name = "return_global_addr",
        .slot_name = "global_ptr",
    });
    const std::vector<Finding> findings =
        return_pointer_origin_findings(source, "src/names.cx", positive_report);
    assert(findings.size() == 1);
    assert(findings[0].rule == return_pointer_origin_rule_id);
}

void test_report_local_source_filtering() {
    const std::string source = "int* h() {\n    return p;\n}\n";

    ReturnPointerOriginsReport foreign_report;
    foreign_report.source = "src/other.cx";
    foreign_report.entries.push_back(ReturnPointerOriginEntry{
        .point = ReturnPointerSourcePoint{2, 5},
        .origins = {ReturnPointerOriginKind::local_slot},
    });
    assert(return_pointer_origin_findings(source, "src/h.cx", foreign_report).empty());

    ReturnPointerOriginsReport empty_source_report;
    empty_source_report.entries.push_back(ReturnPointerOriginEntry{
        .source = "src/h.cx",
        .point = ReturnPointerSourcePoint{2, 5},
        .origins = {ReturnPointerOriginKind::local_slot},
    });
    assert(return_pointer_origin_findings(source, "src/h.cx", empty_source_report).empty());

    ReturnPointerOriginsReport mixed_entries_report;
    mixed_entries_report.source = "src/h.cx";
    mixed_entries_report.entries.push_back(ReturnPointerOriginEntry{
        .source = "src/foreign.cx",
        .point = ReturnPointerSourcePoint{2, 5},
        .origins = {ReturnPointerOriginKind::local_slot},
    });
    mixed_entries_report.entries.push_back(ReturnPointerOriginEntry{
        .source = std::string(),
        .point = ReturnPointerSourcePoint{2, 5},
        .origins = {ReturnPointerOriginKind::local_slot},
    });
    mixed_entries_report.entries.push_back(ReturnPointerOriginEntry{
        .source = "src/./h.cx",
        .point = ReturnPointerSourcePoint{2, 5},
        .origins = {ReturnPointerOriginKind::local_slot},
    });
    const std::vector<Finding> findings =
        return_pointer_origin_findings(source, "src/h.cx", mixed_entries_report);
    assert(findings.size() == 1);
    assert(findings[0].offset == source.find("return p;"));
}

void test_invalid_or_mid_utf8_source_points_are_rejected() {
    const std::string source =
        "int* u() {\r\n"
        "    // \xc3\xa9\r\n"
        "    return p;\r\n"
        "}\r\n";

    ReturnPointerOriginsReport report;
    report.source = "src/u.cx";
    report.entries.push_back(ReturnPointerOriginEntry{
        .point = std::nullopt,
        .origins = {ReturnPointerOriginKind::local_slot},
    });
    report.entries.push_back(ReturnPointerOriginEntry{
        .point = ReturnPointerSourcePoint{0, 1},
        .origins = {ReturnPointerOriginKind::local_slot},
    });
    report.entries.push_back(ReturnPointerOriginEntry{
        .point = ReturnPointerSourcePoint{1, 0},
        .origins = {ReturnPointerOriginKind::local_slot},
    });
    report.entries.push_back(ReturnPointerOriginEntry{
        .point = ReturnPointerSourcePoint{99, 1},
        .origins = {ReturnPointerOriginKind::local_slot},
    });
    report.entries.push_back(ReturnPointerOriginEntry{
        .point = ReturnPointerSourcePoint{1, 12},
        .origins = {ReturnPointerOriginKind::local_slot},
    });
    // Line 2 column 9 points at the UTF-8 continuation byte 0xa9.
    report.entries.push_back(ReturnPointerOriginEntry{
        .point = ReturnPointerSourcePoint{2, 9},
        .origins = {ReturnPointerOriginKind::local_slot},
    });

    assert(return_pointer_origin_findings(source, "src/u.cx", report).empty());

    // Line 2 column 8 points at the UTF-8 lead byte 0xc3.
    report.entries.push_back(ReturnPointerOriginEntry{
        .point = ReturnPointerSourcePoint{2, 8},
        .origins = {ReturnPointerOriginKind::local_slot},
    });
    const std::vector<Finding> findings =
        return_pointer_origin_findings(source, "src/u.cx", report);
    assert(findings.size() == 1);
    assert(findings[0].offset == source.find("\xc3\xa9"));
}

} // namespace

int main() {
    test_positive_local_slot_projects_exact_source_point();
    test_mixed_local_and_non_local_without_unknown_warns();
    test_unknown_ambiguity_suppresses_warning();
    test_does_not_infer_from_names();
    test_report_local_source_filtering();
    test_invalid_or_mid_utf8_source_points_are_rejected();
    return 0;
}
