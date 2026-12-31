// SPDX-License-Identifier: Apache-2.0
// Test main linked in place of CX's main.cpp. All command services, scenario
// generation, child execution and record publication are production functions.
#include "scenario.hpp"
#include <iostream>

int main(int argc, char **argv) {
    using namespace cx;
    try {
        if (argc != 2)
            return 64;
        Plan plan;
        plan.root = fs::current_path();
        plan.target = host();
        plan.roots = {"record-call"};
        auto &node = plan.nodes["record-call"];
        node.alias = node.id = "record-call";
        node.dir = plan.root;
        Options request;
        request.command = "call";
        request.compiler = "cxc";
        request.cpp = 29;
        request.json = true;
        request.save = "recorded-call";
        request.arg = "sample_answer()";
        request.modules = {"recordsample"};
        request.expected = "42";
        if (string(argv[1]) == "generate") {
            const auto source = compact_call(node, request);
            if (source.empty())
                return 65;
            std::cout << source;
            return 0;
        }
        if (string(argv[1]) != "observe")
            return 64;
        auto build = Json::parse(read(plan.root / "child-build.json"));
        node.cfg = build.at("plan").at("packages").at(node.alias).at("config");
        auto image = path(build.at("outputs").at(node.alias).get<string>());
        Compiler compiler("native-sdk-freestanding-runtime", plan.root, plan.target.id);
        if (compiler.driver_digest != build.at("compiler").at("driverSha256").get<string>() ||
            file_hash(image) != build.at("linkDetails").at(node.alias).at("outputSha256").get<string>())
            fail("test", "child build differs from its receipt");
        // record_call reads the source label/hash and hashes the ordered unit
        // keys. Ordinary DAG receipts supply physical object hashes, so these
        // explicit test keys do not depend on host command cache internals.
        for (auto &unit : build.at("units")) {
            auto source = path(unit.at("source").get<string>());
            auto label = u8(source.filename());
            const bool generated = label == "main.cpp";
            if (source.parent_path() != plan.root || (!generated && label != "sample.cppm"))
                fail("test", "unexpected fixture source");
            if (generated && read(source) != compact_call(node, request))
                fail("test", "unrelated compact expression source");
            unit["label"] = label;
            unit["key"] = unit.at("objectSha256");
            unit["sourceSha256"] = file_hash(source);
            unit["test"] = generated ? "cx-call" : "";
            if (generated)
                unit["serializer"] = "compact";
        }
        return record_call(plan, compiler, request, build, image);
    } catch (const cx::internal::Failure &error) {
        std::cerr << Json{{"code", error.code}, {"message", error.what()}}.dump() << "\n";
        return 73;
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\n";
        return 74;
    }
}
