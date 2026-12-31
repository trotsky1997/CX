// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "arguments.hpp"

namespace cx::cli {
inline void bind_project_options(Command *s, Options &options) {
    s->option("-p,--package", options.selector, "Workspace member alias");
    s->option("--feature", options.features,
              "Enable a declared package feature or set FLAG=false")
        ->list();
    s->option("--target", options.target, "Target preset, e.g. linux-arm64");
    s->option("--experiment", options.experiment,
              "Apply a named workspace experiment to target packages");
    s->option("--cpp", options.cpp, "Require a C++ mode")->choices({"23", "26", "29"});
}

inline void bind_config_options(Command *config, Options &options) {
    auto check_config =
        config->flag("--check", options.format_check,
                     "Check manifests and the selected configuration without building");
    auto authored =
        config->flag("--toml", options.preview, "Print merged authored TOML without editing files")
            ->excludes(check_config);
    auto detail =
        config->option("--explain", options.query, "Trace a resolved TOML field to its definitions")
            ->excludes(authored)
            ->excludes(check_config);
    config->flag("--workspace", options.workspace, "Check all members or print the root manifest")
        ->excludes(detail);
    config->flag("--json", options.json, "Machine-readable results")->excludes(authored);
}
} // namespace cx::cli
