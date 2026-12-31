// SPDX-License-Identifier: Apache-2.0
// Link the real leaf implementations against the same client in both trees.
#include "feature_catalog.hpp"
#include "msvc_link_argument_roles.hpp"
#include "cps_cmake_consumer.hpp"
#include "cps_pkgconfig_export.hpp"
#include "cps_relocatable_install_paths.hpp"
#include "cps_search_work.hpp"
#include "cx.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <string>

namespace {
void field(const std::string& value) {
    std::cout << value.size() << ':' << value;
}

void trials() {
    const auto& probes = cx::feature_catalog::experiments();
    assert(!probes.empty());
    for (const auto& trial : probes) {
        field(trial.name);
        field(trial.standard);
        field(trial.source);
        field(trial.consumer);
        field(trial.revision);
        field(trial.reject);
        for (const auto& option : trial.gcc_flags) field(option);
        for (const auto& message : trial.diagnostics) field(message);
        auto [edition, switches] = cx::proposal_requirements(trial.revision);
        field(std::to_string(edition));
        for (const auto& option : switches) field(option);
    }
    assert(cx::proposal_requirements("P2688R7").first == 29);
    assert(cx::proposal_requirements("").first == 0);
}

void response() {
    using namespace cx::msvc;
    const auto args = classify_msvc_link_response(R"("/OUT:C:\bin dir\a.exe" obj.obj /PDB)");
    assert(args.size() == 3 && args[0].role == LinkArgumentRole::output);
    assert(args[0].value == R"(C:\bin dir\a.exe)" && args[2].missing_value);
    for (const auto& arg : args) {
        for (const auto& token : arg.spelling) field(token);
        field(arg.value);
    }
    try {
        (void)parse_msvc_response(std::string("a\0b", 3));
        assert(false);
    } catch (const ResponseError& error) {
        assert(error.code() == ResponseErrorCode::syntax);
        field(error.what());
    }
}

void components() {
    using namespace cx::cps;
    auto component = parse_component(":core@@", "demo", "Release");
    assert(component && component->component == "core" && component->same_configuration);
    const auto missing = parse_component(":core");
    assert(!missing && missing.error().code == "cps.missing-current-package");
    const auto root = cx::fs::absolute("local");
    const auto pkg = root / "demo" / "cps" / "demo.cps";
    cx::fs::create_directories(pkg.parent_path());
    std::ofstream(pkg) << "{}\n";
    SearchOptions options;
    options.environment_paths.push_back(root);
    SearchWork work;
    auto paths = find_candidates("demo", options, {}, work);
    assert(paths && paths->size() == 1 && paths->front() == pkg && work.candidates == 1);
    const auto bad_path = find_candidates("../demo", options);
    assert(!bad_path && bad_path.error().code == "invalid_name");
    field(std::to_string(work.candidate_probes));

    Usage use;
    use.includes = {"/opt/test/include"};
    use.definitions = {"SDK=1"};
    use.link_libraries = {"first", "second"};
    auto relocated = relocatable_usage("/opt/test", use);
    assert(relocated && relocated->includes.front() == "@prefix@/include");
    field(relocated->includes.front());
    auto cmake = cmake_consumer(use, {"Demo::core"});
    assert(cmake && cmake->find("INTERFACE_COMPILE_DEFINITIONS [[SDK=1]]") != std::string::npos);
    field(*cmake);
    PkgConfigExportOptions pc{"demo", "Demo SDK", "", "1.0"};
    auto exported = pkgconfig_export(use, {}, pc);
    assert(exported && exported->find("Libs: -lfirst -lsecond\n") != std::string::npos);
    field(*exported);
    pc.description = "bad\nmetadata";
    const auto bad_pc = pkgconfig_export(use, {}, pc);
    assert(!bad_pc && bad_pc.error().code == "pkgconfig.invalid_metadata");
    use.definitions = {"A=1;B=2"};
    const auto bad_definition = cmake_consumer(use, {"Demo::core"});
    assert(!bad_definition && bad_definition.error().code == "cmake-definition");
}
} // namespace

int main() {
    trials();
    response();
    components();
}
