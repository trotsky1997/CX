// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_flow.hpp"

#include <cassert>
#include <filesystem>
#include <string>
#include <vector>

namespace {
using namespace cx;
using namespace cx::upstream_native;

Json step(const string& id, const Json& extra = Json::object()) {
    Json value = extra;
    value["id"] = id;
    value["operation"] = "import";
    return value;
}

Path state_path(const string& name) {
    return fs::temp_directory_path() / ("cx-catalog-pipeline-" + name + ".json");
}

void remove_state(const Path& path) {
    std::error_code ec;
    fs::remove(path, ec);
}

void dependency_order() {
    const Path file = state_path("order");
    remove_state(file);
    Json steps = Json::array({step("consumer", Json{{"dependsOn", Json::array({"producer"})}}), step("producer")});
    std::vector<string> called;
    const Json result = catalog_pipeline(file, steps, [&](const Json& input) {
        called.push_back(input["id"].get<string>());
        if (input["id"] == "consumer") {
            assert(input["dependencies"]["producer"]["id"] == "producer");
        }
        return Json{{"id", input["id"]}};
    });
    assert((called == std::vector<string>{"producer", "consumer"}));
    assert(result["status"] == "completed");
    remove_state(file);
}

void retry_and_blocked_dependency() {
    const Path file = state_path("retry");
    remove_state(file);
    Json steps = Json::array({step("source", Json{{"maxRetries", 1}}),
                              step("dependent", Json{{"dependsOn", Json::array({"source"})}})});
    int source_calls = 0;
    int dependent_calls = 0;
    Json result = catalog_pipeline(file, steps, [&](const Json& input) {
        if (input["id"] == "dependent") {
            ++dependent_calls;
            return Json{{"ok", true}};
        }
        ++source_calls;
        if (source_calls == 1) return Json{{"ok", false}, {"code", "transient"}};
        return Json{{"ok", true}};
    });
    assert(source_calls == 2 && dependent_calls == 1);
    assert(result["steps"][0]["attempts"] == 2);
    assert(result["steps"][0]["attemptFailures"].size() == 1);
    remove_state(file);

    Json blocked_steps = Json::array({step("source"), step("dependent", Json{{"dependsOn", Json::array({"source"})}})});
    dependent_calls = 0;
    result = catalog_pipeline(file, blocked_steps, [&](const Json& input) {
        if (input["id"] == "dependent") ++dependent_calls;
        return Json{{"ok", false}, {"message", "failed"}};
    });
    assert(dependent_calls == 0);
    assert(result["steps"][1]["status"] == "blocked");
    remove_state(file);
}

void resume_descriptor_and_partial_coverage() {
    const Path file = state_path("resume");
    remove_state(file);
    Json original = Json::array({step("one", Json{{"request", Json{{"source", "alpha"}}}}),
                                 step("two", Json{{"dependsOn", Json::array({"one"})}})});
    int calls = 0;
    const PipelineAction successful = [&](const Json&) {
        ++calls;
        return Json{{"ok", true}, {"coverage", Json{{"partial", true}}}};
    };
    Json result = catalog_pipeline(file, original, successful);
    assert(calls == 2 && result["partial"] == true);
    result = catalog_pipeline(file, original, successful);
    assert(calls == 2);
    assert(result["steps"][0]["resumed"] == true);
    assert(result["steps"][1]["resumed"] == true);

    Json changed = original;
    changed[0]["request"]["source"] = "beta";
    result = catalog_pipeline(file, changed, successful);
    assert(calls == 3);
    assert(result["steps"][0]["resumed"] == false);
    assert(result["steps"][1]["resumed"] == true);
    assert(result["coverage"]["sources"][0] == "beta");

    Json partial_steps = Json::array({step("done"), step("failed")});
    result = catalog_pipeline(file, partial_steps, [](const Json& input) {
        if (input["id"] == "failed") return Json{{"status", "failed"}};
        return Json{{"ok", true}};
    });
    assert(result["partial"] == true);
    assert(result["coverage"]["completedSteps"] == 1);
    assert(result["coverage"]["failedSteps"] == 1);
    remove_state(file);
}

void cycle_is_rejected_before_action() {
    const Path file = state_path("cycle");
    remove_state(file);
    Json steps = Json::array({step("a", Json{{"dependsOn", Json::array({"b"})}}),
                              step("b", Json{{"dependsOn", Json::array({"a"})}})});
    bool called = false;
    bool rejected = false;
    try {
        (void)catalog_pipeline(file, steps, [&](const Json&) {
            called = true;
            return Json{{"ok", true}};
        });
    } catch (const internal::Failure& error) {
        rejected = error.code == "catalog.pipeline.cycle_detected";
    }
    assert(rejected && !called);
    remove_state(file);
}
} // namespace

int main() {
    dependency_order();
    retry_and_blocked_dependency();
    resume_descriptor_and_partial_coverage();
    cycle_is_rejected_before_action();
}
