// SPDX-License-Identifier: Apache-2.0
#include "cxanalyzer_command.hpp"
#include <iostream>
#include "analyzer_project.hpp"
#include <cx/analyzer/command.hpp>
namespace cx {
int analyzer_command(const Options& options) {
    if (options.analyzer_project && options.analyzer_operation == "capabilities") {
        auto capabilities = analyzer::Context::capabilities();
        capabilities["project"] = {{"configuration", "analyzer"}, {"normalCheck", true}, {"existingMaterials", ".cx/compile_facts.json"},
            {"explicitRefresh", true}, {"compilerInvocation", "recorded-single-C++-translation-unit-native-CXC"}, {"automaticDependencyResolution", false}, {"crossTranslationUnitSemantics", false}};
        std::cout << capabilities.dump(2) << '\n'; return 0;
    }
    if (options.analyzer_project && options.analyzer_operation != "capabilities") return analyzer_project_command(options);
    analyzer::Command command;
    command.operation = options.analyzer_operation;
    command.directory = path(options.analyzer_directory);
    command.input = path(options.analyzer_input); command.documents = path(options.analyzer_documents); command.query = path(options.analyzer_query);
    for (const auto& value : options.analyzer_facts) command.facts.push_back(path(value));
    for (const auto& value : options.analyzer_sources) command.sources.push_back(path(value));
    command.json = options.json;
    return analyzer::run_command(command, std::cin, std::cout, std::cerr);
}
}
