// SPDX-License-Identifier: Apache-2.0
#include "../src/native_resource_stage.hpp"

#include <cassert>
#include <fstream>

namespace {

cx::Plan fixture(const cx::Path &root) {
    using namespace cx;
    Plan plan;
    plan.root = root;
    plan.target.id = "test-target";
    Node node;
    node.id = "ui@1#target";
    node.alias = "ui";
    node.dir = root / "ui";
    node.cfg = {{"name", "ui"}, {"version", "1"}, {"cpp", "20"},
                {"native", {{"kind", "library"}, {"resourceOutputs", Json::array({
                    {{"package", "ui"}, {"resource", "images/icon.bin"},
                     {"kind", "asset"}, {"path", "build/icon.bin"}},
                    {{"package", "ui"}, {"resource", "data/table.bin"},
                     {"kind", "data"}, {"path", "build/table.bin"}}
                })}}}};
    plan.nodes.emplace(node.id, node);
    plan.roots = {node.id};
    plan.order = {node.id};
    return plan;
}

void write_file(const cx::Path &file, const char *contents) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream stream(file, std::ios::binary);
    stream << contents;
}

} // namespace

int main() {
    using namespace cx;
    Temp scratch;
    const Path root = scratch.dir / "workspace";
    write_file(root / "ui/build/icon.bin", "icon");
    write_file(root / "ui/build/table.bin", "table");
    const Path app = scratch.dir / "app" / "resources";
    const auto report = stage_native_resources(fixture(root), app);
    assert(report.at("format") == "cx-native-resource-stage/1");
    assert(report.at("copies").size() == 2);
    assert(report.at("copies").at(0).at("destination") == u8(app / "images/icon.bin"));
    assert(read(app / "images/icon.bin") == "icon");
    assert(read(app / "data/table.bin") == "table");

    // A missing declared source fails before replacing the caller's output.
    write_file(app / "keep.bin", "preserved");
    fs::remove(root / "ui/build/table.bin");
    bool failed = false;
    try { (void)stage_native_resources(fixture(root), app); }
    catch (const internal::Failure &failure) { failed = failure.code == "native-resource-stage"; }
    assert(failed);
    assert(read(app / "keep.bin") == "preserved");
    return 0;
}
