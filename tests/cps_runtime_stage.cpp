// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_runtime_stage.hpp"
#include <cassert>

namespace {
using namespace cx;
using namespace cx::cps;
Path material(const Path& root, const string& name, const string& bytes) {
    const auto file = root / path(name);
    fs::create_directories(file.parent_path());
    write(file, bytes);
    return fs::absolute(file);
}
RuntimePlan plan(const std::vector<Path>& sources, const Path& destination) {
    Usage usage;
    for (const auto& source : sources) usage.runtime_files.push_back(u8(source));
    RuntimePlanOptions options;
    options.destination_directory = destination;
    options.configuration = "Release";
#ifdef _WIN32
    options.target = {{"kernel","windows"}};
    options.windows = true;
#else
    options.target = {{"kernel","linux"}};
#endif
    auto result = runtime_plan(usage, options);
    assert(result);
    return std::move(*result);
}
void explicit_copy_and_known_conflict_before_writes() {
    Temp temporary;
    const auto a = material(temporary.dir / "source", "a.bin", "first runtime");
    const auto b = material(temporary.dir / "source", "b.bin", "second runtime");
    const auto destination = temporary.dir / "stage" / "runtime";
    auto result = stage_runtime(plan({a,b}, destination), {destination});
    assert(result && result->at("ok") == true && result->at("copiedFiles") == 2 && result->at("executed") == false);
    assert(read(destination / "a.bin") == "first runtime" && read(destination / "b.bin") == "second runtime");
    assert(result->at("files")[0].at("status") == "copied");
    assert(result->at("configuration") == "Release");
    const auto blocked = temporary.dir / "blocked";
    material(blocked, "b.bin", "keep existing");
    result = stage_runtime(plan({a,b}, blocked), {blocked});
    assert(!result && result.error().code == "cps-stage-destination-exists");
    assert(!fs::exists(blocked / "a.bin") && read(blocked / "b.bin") == "keep existing");
}
void explicit_replace_changes_only_the_named_file() {
    Temp temporary;
    const auto source = material(temporary.dir / "source", "library.bin", "new runtime");
    const auto outside = material(temporary.dir / "outside", "unchanged.bin", "old outside bytes");
    const auto destination = temporary.dir / "stage";
    fs::create_directories(destination);
    std::error_code link_error;
    fs::create_hard_link(outside, destination / "library.bin", link_error);
    if (link_error) material(destination, "library.bin", "old runtime");
    auto result = stage_runtime(plan({source}, destination), {destination,true});
    assert(result && result->at("ok") == true && result->at("copiedFiles") == 1);
    assert(read(destination / "library.bin") == "new runtime");
    assert(read(outside) == "old outside bytes");
    assert(read(source) == "new runtime");
}
void source_destination_and_containment_conflicts() {
    Temp temporary;
    const auto source = material(temporary.dir / "source", "library.bin", "source stays");
    auto result = stage_runtime(plan({source}, source.parent_path()), {source.parent_path(),true});
    assert(!result && result.error().code == "cps-stage-source-destination");
    assert(read(source) == "source stays");
    const auto destination = temporary.dir / "stage";
    auto escaped = plan({source}, destination);
    escaped.files[0].destination = temporary.dir / "elsewhere.bin";
    result = stage_runtime(escaped, {destination});
    assert(!result && result.error().code == "cps-stage-destination");
    assert(!fs::exists(destination) && !fs::exists(temporary.dir / "elsewhere.bin"));
    auto absent = plan({source}, destination);
    absent.files[0].source = temporary.dir / "missing.bin";
    result = stage_runtime(absent, {destination});
    assert(!result && result.error().code == "cps-stage-source");
    assert(!fs::exists(destination));
    result = stage_runtime(plan({source}, destination), {path("https://remote.invalid/runtime")});
    assert(!result && result.error().code == "cps-stage-destination");
    assert(!fs::exists(destination));
}
void aliases_of_other_selected_sources_are_not_overwritten() {
    Temp temporary;
    const auto a = material(temporary.dir / "source", "a.bin", "selected source A");
    const auto b = material(temporary.dir / "source", "b.bin", "selected source B");
    const auto destination = temporary.dir / "stage";
    fs::create_directories(destination);
    std::error_code link_error;
    fs::create_hard_link(a, destination / "b.bin", link_error);
    if (link_error) return;
    auto result = stage_runtime(plan({a,b}, destination), {destination,true});
    assert(!result && result.error().code == "cps-stage-source-destination");
    assert(!fs::exists(destination / "a.bin") && read(a) == "selected source A" && read(b) == "selected source B");
}
void explicit_local_source_link_retains_the_declared_filename() {
    Temp temporary;
    const auto target = material(temporary.dir / "source", "library.bin.1", "installed runtime");
    const auto alias = target.parent_path() / "library.bin";
    std::error_code link_error;
    fs::create_symlink(target, alias, link_error);
    if (link_error) return;
    const auto destination = temporary.dir / "stage";
    auto result = stage_runtime(plan({alias}, destination), {destination});
    assert(result && result->at("ok") == true);
    assert(read(destination / "library.bin") == "installed runtime");
    assert(!fs::is_symlink(destination / "library.bin"));
    assert(path(result->at("files")[0].at("resolvedSource").get<string>()) == fs::canonical(target));
}
} // namespace

int main() {
    explicit_copy_and_known_conflict_before_writes();
    explicit_replace_changes_only_the_named_file();
    source_destination_and_containment_conflicts();
    aliases_of_other_selected_sources_are_not_overwritten();
    explicit_local_source_link_retains_the_declared_filename();
}
