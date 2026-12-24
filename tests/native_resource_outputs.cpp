// SPDX-License-Identifier: Apache-2.0
#include "../src/native_resource_outputs.hpp"

#include <cassert>

namespace {

cx::Plan resource_fixture() {
    using namespace cx;
    Plan plan;
    plan.root = path("workspace");
    plan.target.id = "aarch64-linux-gnu";
    Node generator;
    generator.id = "schema-tool@1#host";
    generator.alias = "schema-tool";
    generator.is_host = true;
    generator.cfg = {{"name", "schema-tool"}, {"version", "1"},
                     {"native", {{"kind", "executable"}}}};
    plan.nodes.emplace(generator.id, generator);
    Node consumer;
    consumer.id = "ui@1#target";
    consumer.alias = "ui";
    consumer.dir = plan.root / "ui";
    consumer.tools = {generator.id};
    consumer.cfg = {{"name", "ui"}, {"version", "1"},
        {"native", {{"kind", "library"}, {"resourceOutputs", Json::array({
            {{"package", "ui"}, {"resource", "shaders/main.spv"},
             {"kind", "shader"}, {"path", "build/main.spv"}, {"generator", generator.id}},
            {{"package", "ui"}, {"resource", "models/scene.bin"},
             {"kind", "model"}, {"path", "build/scene.bin"}, {"generator", generator.id}},
            {{"package", "ui"}, {"resource", "assets/ui.pack"},
             {"kind", "asset-pack"}, {"path", "build/ui.pack"}},
            {{"package", "ui"}, {"resource", "schema/scene.hpp"},
             {"kind", "capnp"}, {"path", "build/scene.hpp"}, {"generator", generator.id}},
            {{"package", "ui"}, {"resource", "schema/scene.schema"},
             {"kind", "schema"}, {"path", "build/scene.schema"}}
        })}}}};
    plan.nodes.emplace(consumer.id, consumer);
    plan.roots = {consumer.id};
    plan.order = {generator.id, consumer.id};
    return plan;
}

bool rejects(const cx::Plan &plan) {
    try {
        (void)cx::native_resource_outputs(plan);
    } catch (const cx::internal::Failure &failure) {
        return failure.code == "native-resource-output";
    }
    return false;
}

} // namespace

int main() {
    using namespace cx;
    auto plan = resource_fixture();
    const auto report = native_resource_outputs(plan);
    assert(report.at("format") == "cx-native-resource-outputs/1");
    assert(report.at("target") == plan.target.id);
    const auto &outputs = report.at("outputs");
    assert(outputs.size() == 5);
    assert(outputs.at(0).at("consumer") == "ui@1#target");
    assert(outputs.at(0).at("role") == "target");
    assert(outputs.at(0).at("generator").at("node") == "schema-tool@1#host");
    assert(outputs.at(0).at("generator").at("role") == "host");
    assert(outputs.at(0).at("path") == u8((plan.root / "ui/build/main.spv").lexically_normal()));
    assert(outputs.at(2).at("generator").is_null());
    assert(outputs.at(3).at("resource") == "schema/scene.hpp");

    auto &entries = plan.nodes.at("ui@1#target").cfg["native"]["resourceOutputs"];
    entries.push_back(entries.at(0));
    assert(rejects(plan));
    entries.erase(entries.size() - 1);
    entries[0]["resource"] = "../escape";
    assert(rejects(plan));
    entries[0]["resource"] = "shaders/main.spv";
    entries[0]["generator"] = "missing";
    assert(rejects(plan));
    entries[0]["generator"] = "schema-tool@1#host";
    plan.nodes.at("schema-tool@1#host").is_host = false;
    assert(rejects(plan));
    plan.nodes.at("schema-tool@1#host").is_host = true;
    plan.nodes.at("ui@1#target").tools.clear();
    assert(rejects(plan));
    return 0;
}
