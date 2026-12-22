#pragma once
#include "cx.hpp"

namespace cx {
struct InteractiveOptions {
    bool project = false, type = false;
    string script, engine;
    Strings headers, imports, dependencies;
};

// Carries the prepared translation unit through the normal project build. The
// result is captured under the project lock, before another build can replace it.
struct InteractiveBuild {
    string source, snapshot;
    bool scripted = false;
    Path cwd, file;
    std::vector<int> line_offsets;
    int lines = 0;
    internal::ProcessResult execution{};
    Json compiler, build;
    double millis = 0;
    void run(const Path &program, const Options &opt);
};

int interactive(const Options &options, const InteractiveOptions &request);
int build_interaction(const Plan &plan, const Options &options);
} // namespace cx
