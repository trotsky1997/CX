// SPDX-License-Identifier: Apache-2.0
#include "native_resource_stage.hpp"
#include "native_artifacts.hpp"
#include <cassert>

using namespace cx;
namespace {
Json config(const string &name, const string &kind) {
    return {{"name", name}, {"version", "1.0"}, {"cpp", 20}, {"native", {{"kind", kind}}}};
}
Json output(const string &package, const string &resource, const string &source) {
    return {{"package", package}, {"resource", resource}, {"path", source}, {"kind", "data"}};
}
Plan fixture(const Path &root) {
    Plan result; result.root = root; result.target.id = "linux-x64"; result.roots = {"app"};
    Node library{"library", "Library", root/"lib", false, config("Library", "static"), {}, {}};
    library.cfg["native"]["resourceOutputs"] = Json::array({output("Library", "models/table.bin", "assets/table.bin")});
    Node host{"generator", "Generator", root/"tool", true, config("Generator", "app"), {}, {}};
    // Neither of these files is created. They must not enter the app closure.
    host.cfg["native"]["resourceOutputs"] = Json::array({output("Generator", "tool/input.bin", "assets/missing.bin")});
    Node unused{"unrelated", "Unrelated", root/"other", false, config("Unrelated", "static"), {}, {}};
    unused.cfg["native"]["resourceOutputs"] = Json::array({output("Unrelated", "other/input.bin", "assets/missing.bin")});
    Node app{"app", "Application", root/"app", false, config("Application", "app"), {"library"}, {"generator"}};
    app.cfg["native"]["resourceStage"] = Json::object();
    app.cfg["native"]["resourceOutputs"] = Json::array({output("Application", "themes/default.json", "assets/theme.json")});
    result.order = {"generator", "library", "app"};
    result.nodes.emplace(app.id, app); result.nodes.emplace(library.id, library);
    result.nodes.emplace(host.id, host); result.nodes.emplace(unused.id, unused);
    return result;
}
template<class Function> bool rejects(Function function) {
    try { function(); }
    catch (const internal::Failure &failure) { return failure.code == "native-resource-stage"; }
    return false;
}
}
int main() {
    Temp scratch;
    const auto root = fs::absolute(scratch.dir/"workspace").lexically_normal();
    auto plan = fixture(root);
    // Planning is independent of existing sources and executable files.
    const auto pending = native_resource_stage_requests(plan);
    assert(pending.at("applications").size() == 1);
    const auto &request = pending.at("applications")[0];
    assert(request.at("application") == "app" && request.at("requestedDirectory") == "resources");
    assert(request.at("state") == "awaiting-linked-output" && !request.contains("directory"));
    assert(request.at("outputs").size() == 2);
    for (const auto &resource : request.at("outputs"))
        assert(resource.at("consumer") == "app" || resource.at("consumer") == "library");

    const std::map<string, Path> products{{"app", root/"build/dev/demo"}, {"library", root/"build/dev/libdemo.a"}};
    const auto prepared = native_resource_stage_requests(plan, products);
    assert(prepared.at("applications")[0].at("directory") == u8(root/"build/dev/resources"));
    const auto seed = [](const Path &file, const string &text) {
        fs::create_directories(file.parent_path()); write(file, text);
    };
    seed(root/"app/assets/theme.json", "{\"title\":\"owned resource\"}");
    seed(root/"lib/assets/table.bin", "owned model bytes");
    seed(root/"build/dev/demo", "linked-app-artifact-fixture");
    seed(root/"build/dev/libdemo.a", "linked-library-artifact-fixture");
    seed(root/"build/dev/resources/stale.bin", "old managed resource");
    const auto staged = stage_native_app_resources(plan, products);
    assert(staged.at("format") == "cx-native-resource-stages/1" && staged.at("ok") == true);
    assert(staged.at("applications").size() == 1);
    const auto &application = staged.at("applications")[0];
    assert(application.at("state") == "committed" && application.at("stage").at("copies").size() == 2);
    assert(read(root/"build/dev/resources/themes/default.json") == "{\"title\":\"owned resource\"}");
    assert(read(root/"build/dev/resources/models/table.bin") == "owned model bytes");
    assert(!fs::exists(root/"build/dev/resources/stale.bin"));
    for (const auto &copy : application.at("stage").at("copies")) {
        assert(copy.at("state") == "copied");
        assert(copy.at("role") == "target" && copy.contains("consumer") && copy.contains("package"));
        assert(copy.at("consumer") != "generator" && copy.at("consumer") != "unrelated");
    }
    Compiler compiler; compiler.family = "cxc"; compiler.triple = "x86_64-unknown-linux-gnu";
    const auto artifacts = native_artifact_report(plan, compiler, Options{}, products,
        {{"app", "linked"}, {"library", "cached"}}, staged);
    assert(artifacts.at("resourceStaging") == staged);
    bool found_app = false;
    for (const auto &artifact : artifacts.at("artifacts")) {
        if (artifact.at("node") == "app") {
            found_app = true; assert(artifact.at("resourceStaging") == application);
        } else assert(!artifact.contains("resourceStaging"));
    }
    assert(found_app);
    // Resource changes use the normal post-link copy path even when no
    // compiler/linker action is required for an unchanged application.
    seed(root/"app/assets/theme.json", "{\"title\":\"updated resource\"}");
    const auto refreshed = stage_native_app_resources(plan, products);
    assert(refreshed.at("ok") == true);
    assert(read(root/"build/dev/resources/themes/default.json") == "{\"title\":\"updated resource\"}");

    // One missing declared source leaves the previously committed managed
    // directory in place and reports the actual failed app as evidence.
    fs::remove(root/"lib/assets/table.bin");
    bool reported = false;
    try { (void)stage_native_app_resources(plan, products); }
    catch (const internal::Failure &failure) {
        assert(failure.code == "native-resource-stage");
        const auto &partial = failure.evidence.at("resourceStaging");
        reported = partial.at("ok") == false && partial.at("applications")[0].at("application") == "app";
        assert(partial.at("applications")[0].at("state") == "failed");
    }
    assert(reported && read(root/"build/dev/resources/models/table.bin") == "owned model bytes");
    seed(root/"lib/assets/table.bin", "restored source");
    auto collision = plan;
    collision.nodes.at("library").cfg["native"]["resourceOutputs"][0]["resource"] = "themes/default.json";
    assert(rejects([&] { (void)stage_native_app_resources(collision, products); }));
    assert(read(root/"build/dev/resources/models/table.bin") == "owned model bytes");
    auto parent_collision = plan;
    parent_collision.nodes.at("library").cfg["native"]["resourceOutputs"][0]["resource"] = "themes";
    assert(rejects([&] { (void)stage_native_app_resources(parent_collision, products); }));
    for (const auto &name : {"", ".", "../escape", "/absolute", "C:/absolute", "one\\two"}) {
        auto malformed = plan;
        malformed.nodes.at("app").cfg["native"]["resourceStage"]["directory"] = name;
        assert(rejects([&] { (void)native_resource_stage_requests(malformed, products); }));
    }
    auto non_app = plan; non_app.nodes.at("library").cfg["native"]["resourceStage"] = Json::object();
    assert(rejects([&] { (void)native_resource_stage_requests(non_app, products); }));
    assert(rejects([&] { (void)stage_native_app_resources(plan, {}); }));
    auto overlapping = plan;
    Node second{"second", "Second", root/"second", false, config("Second", "app"), {}, {}};
    second.cfg["native"]["resourceStage"] = Json::object(); overlapping.nodes.emplace(second.id, second);
    auto two_products = products; two_products["second"] = root/"build/dev/another-demo";
    assert(rejects([&] { (void)native_resource_stage_requests(overlapping, two_products); }));
    auto no_opt_in = plan; no_opt_in.nodes.at("app").cfg["native"].erase("resourceStage");
    assert(stage_native_app_resources(no_opt_in, products).empty());
}
