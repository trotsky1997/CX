// SPDX-License-Identifier: Apache-2.0
#include "pattern_consumers.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>

int main() {
    using namespace cx;
    Temp fixture;
    const Path root=fixture.dir/"optional-workspace-rules";
    fs::create_directories(root/"alpha");
    fs::create_directories(root/"beta");
    std::ofstream(root/"alpha"/"cx.toml") << "name = \"alpha\"\n";
    std::ofstream(root/"beta"/"cx.toml") << "name = \"beta\"\n";
    const Json explicit_member={{"manual","alpha"}};
    // Omitted exclude, checked actual matching and explicit member retention.
    Json result=workspace_pattern_members(root,
        Json{{"members",explicit_member},{"include",Json::array({"beta"})}});
    assert(result.at("members")==Json({{"manual","alpha"},{"beta","beta"}}));
    assert(result.at("excluded").empty());
    // Omitted include means no discovery, even with an exclusion list.
    result=workspace_pattern_members(root,
        Json{{"members",explicit_member},{"exclude",Json::array({"beta"})}});
    assert(result.at("members")==explicit_member);
    assert(result.at("discovered").empty());
    // Both omitted is also an explicit-members-only model.
    result=workspace_pattern_members(root,Json{{"members",explicit_member}});
    assert(result.at("members")==explicit_member && result.at("discovered").empty());
    // Present non-arrays remain invalid independently.
    for (const auto* field: {"include","exclude"}) {
        bool failed=false;
        try {
            (void)workspace_pattern_members(root,
                Json{{"members",explicit_member},{field,"beta"}});
        } catch(const internal::Failure& e) {
            failed=e.code=="workspace-patterns" &&
                string(e.what())==string(field)+" must be an array";
        }
        assert(failed);
    }
    std::cout<<"CX_S22_WORKSPACE_OPTIONAL_RULES_UNIT_PASS 5\n";
}
