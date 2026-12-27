// SPDX-License-Identifier: Apache-2.0
#include "generate_command.hpp"
#include <iostream>

namespace cx {
int generate_command(const Options &options) {
    const Path root = options.target_root.empty() ? fs::current_path()
                                                 : fs::absolute(options.target_root);
    if (options.source.empty()) fail("generator_specification", "provide --from with a JSON action specification");
    const Path input = path(options.source);
    if (!fs::is_regular_file(input) || fs::is_symlink(input) || fs::file_size(input) > 16u * 1024 * 1024)
        fail("generator_specification", "--from must be a bounded ordinary JSON file");
    Json specification = Json::parse(read(input), nullptr, false);
    if (!specification.is_object()) fail("generator_specification", "generator specification must be an object");
    const string action = options.action.empty() ? string("plan") : options.action;
    Json plan;
    if (action == "cmake" || action == "ninja") {
        migration::Context context(root, options);
        context.entry = options.migration_entry.empty()
            ? (action == "cmake" ? "CMakeLists.txt" : "build.ninja") : options.migration_entry;
        auto graphs = action == "cmake" ? migration::parse_cmake(context) : migration::parse_ninja(context);
        const migration::Graph *selected = nullptr;
        for (const auto &graph : graphs) {
            if (!options.profile.empty() && graph.profile != options.profile) continue;
            if (selected) fail("generator_profile", "select one configuration with --profile");
            selected = &graph;
        }
        if (!selected) fail("generator_profile", "no matching migration configuration");
        const auto commands = specification.value("commands", specification);
        const auto actions = action == "cmake" ? cmake_generated_actions(*selected, commands)
                                                : ninja_generated_actions(*selected, commands);
        plan = generator_plan(root, actions);
    } else if (action == "run-plan") {
        plan = std::move(specification);
    } else if (action == "plan" || action == "run") {
        plan = generator_plan(root, specification);
    } else fail("generator_action", "choose plan, run, run-plan, cmake or ninja");
    Json output = action == "run" || action == "run-plan"
        ? run_generators(root, plan, options) : plan;
    if (!options.out.empty()) write(path(options.out), output.dump(2) + "\n");
    std::cout << output.dump(2) << '\n';
    return output.value("ok", true) ? 0 : 1;
}
}
