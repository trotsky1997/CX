// SPDX-License-Identifier: Apache-2.0
#include "cps_native_header_layout.hpp"

#include <cassert>

using namespace cx;
#include <string>

using namespace cx::cps;

namespace {

NativeFileSetPlan fixture() {
    const Json data = Json::parse(R"json({
        "package": "Example",
        "prefix": "fixture-prefix",
        "files": [
            {"component": "core", "source": "public/core.hpp", "destination": "include/example/core.hpp", "kind": "header"},
            {"component": "extra", "source": "public/extra.hpp", "destination": "include/example/extra.hpp", "kind": "header"},
            {"component": "core", "source": "public/detail.hpp", "destination": "include/example/detail.hpp", "kind": "header"},
            {"component": "core", "source": "meta.json", "destination": "share/meta.json", "kind": "metadata"},
            {"component": "core", "source": "generated.hpp", "destination": "include/generated.hpp", "kind": "generated"}
        ]
    })json");
    NativeFileSetPlan plan;
    // Use an absolute path derived from the current directory without creating
    // or inspecting any fixture files.
    const Path root = std::filesystem::current_path();
    plan.package = data.at("package").get<string>();
    plan.prefix = root / data.at("prefix").get<string>();
    for (const auto& file : data.at("files")) {
        const auto kind = file.at("kind").get<string>();
        const auto type = kind == "header" ? NativePublicFileKind::header :
            kind == "metadata" ? NativePublicFileKind::metadata : NativePublicFileKind::generated;
        plan.copies.push_back({plan.package, file.at("component").get<string>(), type,
            root / file.at("source").get<string>(), Path(file.at("destination").get<string>())});
    }
    return plan;
}

void projects_headers_by_component() {
    const auto plan = fixture();
    const auto result = native_header_layout(plan);
    assert(result);
    assert(result->package == "Example");
    assert(result->components.size() == 2);
    const auto& core = result->components.at("core");
    assert(core.size() == 2);
    assert(core[0].type == "includes");
    assert(core[0].logical == "@prefix@/include/example/core.hpp");
    assert(core[0].resolved == plan.prefix / "include/example/core.hpp");
    assert(core[1].logical == "@prefix@/include/example/detail.hpp");
    assert(result->components.at("extra")[0].logical == "@prefix@/include/example/extra.hpp");
}

void rejects_conflicting_owners() {
    auto plan = fixture();
    plan.copies[1].destination = plan.copies[0].destination;
    const auto result = native_header_layout(plan);
    assert(!result);
    assert(result.error().code == "header_layout_conflict");
}

void rejects_unsafe_paths() {
    auto plan = fixture();
    plan.copies[0].destination = "include/../outside.hpp";
    assert(!native_header_layout(plan));
    plan = fixture();
    plan.copies[0].destination = "../outside.hpp";
    assert(!native_header_layout(plan));
    plan = fixture();
    plan.copies[0].destination = plan.prefix / "absolute.hpp";
    assert(!native_header_layout(plan));
}

void handles_duplicates_and_empty_headers() {
    auto plan = fixture();
    plan.copies.push_back(plan.copies.front());
    auto result = native_header_layout(plan);
    assert(result && result->components.at("core").size() == 2);
    plan.copies.clear();
    result = native_header_layout(plan);
    assert(result && result->components.empty());
}

} // namespace

int main() {
    projects_headers_by_component();
    rejects_conflicting_owners();
    rejects_unsafe_paths();
    handles_duplicates_and_empty_headers();
}
