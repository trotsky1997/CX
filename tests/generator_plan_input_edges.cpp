// SPDX-License-Identifier: Apache-2.0
#include "native_workflow.hpp"
#include <cassert>

using namespace cx;

namespace {
Json action(string id, Strings inputs, Strings outputs, Strings depends = {}, Strings order_only = {}) {
    return {{"id", std::move(id)}, {"program", "unused-local-tool"}, {"arguments", Json::array()},
            {"inputs", std::move(inputs)}, {"outputs", std::move(outputs)},
            {"dependsOn", std::move(depends)}, {"orderOnly", std::move(order_only)}};
}
}

int main() {
    const auto root = fs::absolute(Path("generator-plan-fixture")).lexically_normal();
    auto consumer = action("consumer", {"generated/./config.hpp", "generated/config.hpp", "external.txt"},
                           {"compiled-input.cpp"}, {"prepare"}, {"generated/ready"});
    auto producer = action("config", {"config.in"}, {"generated/config.hpp"});
    auto prepare = action("prepare", {}, {"prepare.out"});
    auto ready = action("ready", {}, {"generated/ready"});
    auto result = generator_plan(root, {{"actions", Json::array({consumer, producer, ready, prepare})}});
    auto& ordered = result.at("actions");
    assert(ordered.size() == 4 && ordered[0]["id"] == "prepare" && ordered[1]["id"] == "config");
    assert(ordered[2]["id"] == "ready" && ordered[3]["id"] == "consumer");
    assert(ordered[3]["dependsOn"] == Json::array({"prepare", "config", "ready"}));
    assert(ordered[3]["orderOnly"] == Json::array({"generated/ready"}));
    assert(ordered[3]["inputs"] == Json::array({"generated/config.hpp", "generated/config.hpp", "external.txt"}));
    consumer["dependsOn"] = {"config", "prepare"};
    auto explicit_plan = generator_plan(root, {{"actions", Json::array({consumer, producer, ready, prepare})}});
    assert(explicit_plan["actions"].back()["dependsOn"] == Json::array({"config","prepare","ready"}));
    auto inplace = action("inplace", {"same"}, {"same"});
    assert(generator_plan(root, {{"actions", Json::array({inplace})}})["actions"][0]["dependsOn"].empty());

    auto a = action("a", {"b.txt"}, {"a.txt"});
    auto b = action("b", {}, {"b.txt"}, {}, {"a.txt"});
    bool rejected = false;
    try { (void)generator_plan(root, {{"actions", Json::array({a,b})}}); }
    catch (const internal::Failure& error) { rejected = error.code == "generator-plan-cycle"; }
    assert(rejected);
}
