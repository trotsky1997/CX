// SPDX-License-Identifier: Apache-2.0
#include "pattern_consumers.hpp"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <string>

namespace {
using namespace cx;
namespace fs = std::filesystem;

void make_member(const Path& root, const string& relative) {
    const Path dir = root / path(relative);
    fs::create_directories(dir);
    std::ofstream(dir / "cx.toml") << "name = \"fixture\"\n";
}

Json spec(Json members, Json include, Json exclude) {
    return Json{{"members", std::move(members)}, {"include", std::move(include)},
                {"exclude", std::move(exclude)}};
}

void workspace_pattern_units() {
    Temp fixture;
    const Path root = fixture.dir / "workspace-pattern-units";
    fs::create_directories(root);
    make_member(root, "alpha");
    make_member(root, "group/beta");
    make_member(root, "group/gamma");

    // Explicit literals are retained alongside glob-discovered members.
    Json result = workspace_pattern_members(
        root, spec(Json{{"manual", "alpha"}}, Json::array({"group/*"}), Json::array()));
    assert(result.at("format") == "cx-workspace-patterns/1");
    assert(result.at("members").at("manual") == "alpha");
    assert(result.at("members").at("beta") == "group/beta");
    assert(result.at("members").at("gamma") == "group/gamma");
    assert(result.at("discovered") == Json::array({"group/beta", "group/gamma"}));

    // Regex rules support search mode, exclusion, and portable relative separators.
    result = workspace_pattern_members(
        root, spec(Json::object(),
                   Json::array({Json{{"regex", "group\\\\(beta|gamma)"}, {"search", true}}}),
                   Json::array({Json{{"regex", "gamma"}, {"search", true}}})));
    assert(result.at("members").contains("beta"));
    assert(!result.at("members").contains("gamma"));
    assert(result.at("members").at("beta") == "group/beta");
    assert(result.at("excluded") == Json::array({"group/gamma"}));

    // Repeated selection rules do not duplicate discovered members.
    result = workspace_pattern_members(
        root, spec(Json::object(), Json::array({"group/*", "group/*"}), Json::array()));
    assert(result.at("discovered") == Json::array({"group/beta", "group/gamma"}));
    assert(result.at("members").size() == 2);

    // No matches yields valid empty collections.
    result = workspace_pattern_members(
        root, spec(Json::object(), Json::array({"missing-*"}), Json::array()));
    assert(result.at("members").empty());
    assert(result.at("discovered").empty());

    bool invalid_pattern_threw = false;
    try {
        (void)workspace_pattern_members(
            root, spec(Json::object(), Json::array({Json{{"regex", "("}}}), Json::array()));
    } catch (const ConfigPatternError& error) {
        invalid_pattern_threw = true;
        assert(error.field == "include[0]");
        assert(error.regex_error.has_value());
    }
    assert(invalid_pattern_threw);
}
} // namespace

int main() {
    workspace_pattern_units();
}
