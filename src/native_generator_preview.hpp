// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_sources.hpp"

namespace cx {
// Projection of an already validated selected generator graph. It observes
// existing inputs but never invokes a generator or grants execution permission.
struct NativeGeneratorPreview {
    std::map<string, string> producers;
    Strings prerequisites, blockers;
    Json tasks = Json::array(), permissions = Json::array(), inputs = Json::array();

    void observe(const Path &root, const string &owner, const string &relative,
                 const string &kind, const string &consumer = {}, bool directory = false) {
        auto file = local(root, relative, "planned input");
        bool present = fs::is_regular_file(file) || (directory && fs::is_directory(file));
        Json row = {{"package",owner},{"file",relative},{"kind",kind},{"present",present}};
        const auto produced = producers.find(relative);
        const bool generated = produced != producers.end() && produced->second != consumer;
        if (generated) {
            row["generatedBy"] = produced->second;
            row["pendingGeneration"] = !present;
        }
        inputs.push_back(std::move(row));
        if (!present && !generated) blockers.push_back(owner + " needs " + relative);
    }
};

inline NativeGeneratorPreview project_native_generator_preview(const Path &root, const string &owner,
                                                                const Json &graph) {
    NativeGeneratorPreview result;
    auto step = [&](const string &id) { return "generate/native/" + owner + "/" + id; };
    for (const auto &action : graph.at("actions")) {
        const auto id = step(action.at("id").get<string>());
        for (const auto &entry : action.at("outputs")) {
            const auto file = entry.get<string>();
            (void)local(root, file, "planned generator output");
            result.producers.emplace(file, id);
        }
    }
    for (const auto &action : graph.at("actions")) {
        const auto id = step(action.at("id").get<string>());
        Strings needs;
        for (const auto &dep : action.at("dependsOn")) needs.push_back(step(dep.get<string>()));
        for (const auto &file : action.at("inputs"))
            result.observe(root, owner, file.get<string>(), "generator-input", id);
        for (const auto &file : action.value("orderOnly", Strings{}))
            result.observe(root, owner, file, "generator-order-only", id, true);
        const auto program = action.at("program").get<string>();
        result.tasks.push_back({{"id",id},{"kind","native-generator"},{"needs",needs},
                                {"program",program},{"outputs",action.at("outputs")},{"executed",false}});
        result.permissions.push_back({{"step",id},{"flag","--allow-tools"},{"program",program}});
        result.prerequisites.push_back(id);
    }
    return result;
}
} // namespace cx
