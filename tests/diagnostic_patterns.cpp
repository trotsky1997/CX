// SPDX-License-Identifier: Apache-2.0
// Link normal CX implementation objects without src/main.cpp. The one argument
// names tests/fixtures/diagnostic-patterns. These tests launch no compiler.
#include "config_patterns.hpp"
#include "diagnostic.hpp"
#include "diagnostic_patterns.hpp"
#include "manifest.hpp"
#include "pattern_consumers.hpp"
#include <functional>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace {
using namespace cx;
void require(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
}
template<class Action>
ConfigPatternError pattern_error(Action &&action) {
    try { action(); }
    catch (const ConfigPatternError &error) { return error; }
    throw std::runtime_error("expected a typed configuration-pattern error");
}
Json configuration(Json rules) {
    return {{"selection", {{"diagnostics", std::move(rules)}}}};
}
Json records() {
    return Json::array({
        {{"code", "CX2002"}, {"severity", "error"}, {"provider", "cxc"},
         {"message", "owner has been moved"}, {"title", "Ownership transferred"},
         {"source", "C:/sample/project/src/a.cpp"},
         {"related", Json::array({{{"severity", "note"}, {"message", "created here"}}})}},
        {{"code", "CX4002"}, {"severity", "warning"}, {"provenance", "sarif"},
         {"message", "unused widget"}, {"title", "Unused widget"},
         {"source", "C:/sample/project/vendor/dependency.hpp"}},
        {{"code", "CX9000"}, {"severity", "error"}, {"provider", "cxc"},
         {"message", "provider=sarif appears only as user text"}, {"title", "Blocked action"},
         {"source", "C:/sample/project/src/b.cpp"}},
        {{"code", "CX.*"}, {"severity", "warning"}, {"provider", "cxc"},
         {"message", "literal metacharacters"}, {"title", "Literal meta code"},
         {"source", "C:/sample/project/generated/c.cpp"}}
    });
}
}

int main(int argc, char **argv) {
    using namespace cx;
    if (argc != 2) {
        std::cerr << "usage: cx-diagnostic-patterns-unit FIXTURE_DIRECTORY\n";
        return 2;
    }
    const Path fixtures = fs::absolute(path(argv[1])).lexically_normal();
    const Path project = path("C:/sample/project");
    int failed = 0;
    auto test = [&](const char *name, const std::function<void()> &action) {
        try { action(); }
        catch (const std::exception &error) {
            ++failed;
            std::cerr << name << ": " << error.what() << '\n';
        }
    };
    test("literal strings remain literal; regex mode is explicit", [&] {
        const auto literal = select_diagnostic_patterns(records(),
            {{"field", "code"}, {"include", Json::array({"CX.*"})}});
        require(literal.at("visible") == 1 && literal.at("records").front().at("code") == "CX.*",
                "a literal pattern became a regex");
        const auto regex = select_diagnostic_patterns(records(),
            {{"include", Json::array({Json{{"regex", "CX.*"}}})}});
        require(regex.at("visible") == 4, "explicit regex did not match the codes");
        const auto full = parse_config_pattern({{"regex", "warn"}, {"flags", Json::array({"ignore-case"})}}, "rule");
        const auto search = parse_config_pattern({{"regex", "warn"}, {"mode", "search"},
                                                  {"flags", Json::array({"ignore-case"})}}, "rule");
        require(!config_pattern_matches(full, "WARNING") && config_pattern_matches(search, "WARNING"),
                "full/search or ignore-case behavior changed");
    });
    test("exclusion wins and result limits preserve input order", [&] {
        const Json rules = {{"include", Json::array({Json{{"regex", "CX.*"}}})},
                             {"exclude", Json::array({"CX4002"})}, {"maxResults", 2}};
        const auto policy = diagnostic_pattern_policy(configuration(rules), project);
        const auto view = diagnostic_pattern_view(records(), policy);
        require(view.at("visible") == 2 && view.at("matched") == 3 && view.at("excluded") == 1,
                "include/exclude/limit precedence changed");
        require(view.at("records").at(0).at("originalOrdinal") == 0 &&
                view.at("records").at(1).at("originalOrdinal") == 2, "selection reordered records");
        require(view.at("truncated") == true && view.at("originalErrors") == 2 &&
                view.at("originalWarnings") == 2, "original diagnostic counts were changed");
        require(view.at("affectsExitStatus") == false, "selection claimed to change the compiler result");
    });
    test("legacy fact groups share the same exclusion priority", [&] {
        const auto view = select_diagnostic_patterns(records(),
            {{"include", {{"code", Json::array({Json{{"regex", "CX.*"}}})}}},
             {"exclude", {{"provider", Json::array({"sarif"})}}}});
        require(view.at("visible") == 3 && view.at("excluded") == 1, "legacy fact groups lost compatibility");
        for (const auto &row : view.at("records"))
            require(row.at("code") != "CX4002", "excluded structured provider remained selected");
    });
    test("file facts use structured source and portable project-relative paths", [&] {
        auto input = records();
        input[0]["source"] = "C:\\sample\\project\\src\\a.cpp";
        input[1]["source"] = "C:/sample/external/src/outside.cpp";
        const auto policy = diagnostic_pattern_policy(configuration(
            {{"field", "file"}, {"include", Json::array({Json{{"regex", R"(^src/.*\.cpp$)"}}})}}), project);
        const auto view = diagnostic_pattern_view(input, policy);
        require(view.at("visible") == 2, "source paths or containment scope were interpreted incorrectly");
        require(view.at("records").at(0).at("originalOrdinal") == 0 &&
                view.at("records").at(1).at("originalOrdinal") == 2, "outside paths entered a relative source selection");
    });
    test("provider selection never infers facts from message text", [&] {
        const auto view = select_diagnostic_patterns(records(),
            {{"field", "provider"}, {"include", Json::array({"sarif"})}});
        require(view.at("visible") == 1 && view.at("records").front().at("code") == "CX4002",
                "provider selection parsed free diagnostic text");
    });
    test("the renderer consumes selection while the original records survive", [&] {
        const auto original = records();
        auto input = original;
        const auto policy = diagnostic_pattern_policy(configuration(
            {{"include", Json::array({Json{{"regex", "CX.*"}}})},
             {"exclude", Json::array({"CX4002", "CX.*"})}}), project);
        apply_diagnostic_pattern_policy(input, policy);
        require(input.size() == original.size() && user_diagnostic("compiler", input),
                "selection changed the failure's structured records");
        const auto rendered = render_diagnostics(input);
        require(rendered.find("Ownership transferred") != string::npos && rendered.find("Blocked action") != string::npos,
                "selected diagnostics were not rendered");
        require(rendered.find("Unused widget") == string::npos && rendered.find("Literal meta code") == string::npos,
                "renderer ignored display selection");
        require(rendered.find("2 diagnostics hidden by configuration") != string::npos, "hidden records were not explained");
        for (auto &record : input) record.erase("displaySelection");
        require(input == original, "selection modified a diagnostic fact or related note");
    });
    test("current policy replaces cached selection and inactive policy clears it", [&] {
        auto input = records();
        const auto none = diagnostic_pattern_policy(configuration(
            {{"exclude", Json::array({Json{{"regex", ".*"}}})}}), project);
        apply_diagnostic_pattern_policy(input, none);
        require(user_diagnostic("compiler", input), "hiding all rows altered semantic failure classification");
        require(diagnostic_summary(input).find("CX2002") != string::npos, "original failure summary changed");
        const auto active_again = diagnostic_pattern_policy(configuration({{"include", Json::array({"CX9000"})}}), project);
        apply_diagnostic_pattern_policy(input, active_again);
        require(input[2].at("displaySelection").at("visible") == true &&
                input[0].at("displaySelection").at("visible") == false, "old cached flags overrode current rules");
        apply_diagnostic_pattern_policy(input, diagnostic_pattern_policy(Json::object(), project));
        require(input == records(), "clearing configuration retained stale display flags");
    });
    test("runtime match errors retain the diagnostic and report unavailable selection", [&] {
        auto input = records();
        input[0]["message"] = string("\xc0\xaf", 2);
        const auto policy = diagnostic_pattern_policy(configuration(
            {{"field", "message"}, {"include", Json::array({Json{{"regex", ".*"}}})}}), project);
        const auto view = diagnostic_pattern_view(input, policy);
        require(view.at("decisions")[0].at("visible") == true &&
                view.at("decisions")[0].at("reason") == "selection-unavailable", "failed matching hid a compiler diagnostic");
        require(view.at("selectionErrors").size() == 1 &&
                view.at("selectionErrors")[0].at("diagnostic").at("pattern_offset") == "unknown",
                "runtime failure invented a pattern offset");
    });
    test("invalid regex retains its exact array field and fragment location", [&] {
        const auto fragment = fixtures / "cx.diagnostics.toml";
        const auto document = parse_toml(read(fragment), u8(fragment));
        const auto error = pattern_error([&] {
            diagnostic_pattern_policy(document, fixtures, fixtures / "cx.toml");
        });
        const auto &diagnostic = error.diagnostics.front();
        require(error.field == "selection.diagnostics.include[1].regex", "regex field path was lost");
        require(diagnostic.at("location").at("file") == u8(fragment) && diagnostic.at("line") == 3 &&
                diagnostic.at("column") == 32, "TOML string value location was not retained");
        require(diagnostic.at("pattern_offset") == "unknown", "TOML column was used as regex offset");
        require(string(error.what()).find("private-pattern-(") == string::npos, "pattern text leaked through an error message");
    });
    test("quoted dots brackets escaped quotes and array indexes stay distinct", [&] {
        const auto file = fixtures / "quoted.toml";
        const auto document = parse_toml(read(file), u8(file));
        const auto &items = document.at("quoted.section").at("key[0]").at("say\"what");
        const string base = R"("quoted.section"."key[0]"."say\"what")";
        const auto invalid_regex = pattern_error([&] { parse_config_pattern(items[0], base + "[0]"); });
        const auto regex_problem = config_pattern_problem(file, invalid_regex);
        require(regex_problem.at("location").at("field") == base + "[0].regex" &&
                regex_problem.at("line") == 3 && regex_problem.at("column") == 13, "quoted key path was split as syntax");
        const auto invalid_flag = pattern_error([&] { parse_config_pattern(items[1], base + "[1]"); });
        const auto flag_problem = config_pattern_problem(file, invalid_flag);
        require(invalid_flag.field == base + "[1].flags[1]" && flag_problem.at("line") == 4,
                "array index in a quoted-key path was lost");
        const auto unknown_key = pattern_error([&] { parse_config_pattern(items[2], base + "[2]"); });
        require(unknown_key.field == base + R"([2]."not.a[0]")", "unknown literal key was treated as a dotted path");
        require(config_pattern_problem(file, unknown_key).at("line") == 5, "quoted unknown key location was lost");
    });
    test("only an explicit engine offset can be reported", [&] {
        const auto file = fixtures / "quoted.toml";
        const string field = R"("quoted.section"."key[0]"."say\"what"[0].regex)";
        ConfigPatternError unavailable(field, "invalid pattern", RegexError{RegexErrorCode::invalid_pattern, 123, false});
        require(config_pattern_problem(file, unavailable).at("pattern_offset") == "unknown", "an unavailable engine offset was exposed");
        ConfigPatternError known(field, "invalid pattern", RegexError{RegexErrorCode::invalid_pattern, 4, true});
        const auto problem = config_pattern_problem(file, known);
        require(problem.at("pattern_offset") == 4 && problem.at("column") == 13, "engine and TOML offsets were conflated");
        Temp missing;
        const auto absent = config_pattern_problem(missing.dir / "cx.toml", unavailable);
        require(!absent.at("location").contains("line") && absent.at("locationPrecision") == "unknown",
                "a missing source produced a fabricated location");
    });
    test("workspace policy and Project package errors reach their original TOML", [&] {
        const auto workspace = fixtures / "workspace";
        const auto workspace_doc = parse_toml(read(workspace / "cx.toml"), u8(workspace / "cx.toml"));
        const auto inherited = pattern_error([&] {
            diagnostic_pattern_policy(configuration(workspace_doc.at("policy").at("selection").at("diagnostics")),
                                      workspace, workspace / "app/cx.toml");
        });
        require(inherited.field == "policy.selection.diagnostics.include[0].regex" &&
                inherited.diagnostics.front().at("source") == u8(workspace / "cx.toml"), "workspace policy was attributed to a member declaration");
        Temp package;
        write(package.dir / "cx.toml", read(fixtures / "cx.toml"));
        write(package.dir / "cx.diagnostics.toml", read(fixtures / "cx.diagnostics.toml"));
        Project actual(package.dir);
        const auto resolved = pattern_error([&] { actual.package(actual.current, host(), 0, ""); });
        require(resolved.field == "selection.diagnostics.include[1].regex" &&
                resolved.diagnostics.front().at("source") == u8(package.dir / "cx.diagnostics.toml"),
                "Project dropped the typed pattern error or fragment location");
    });
    return failed ? 1 : 0;
}
