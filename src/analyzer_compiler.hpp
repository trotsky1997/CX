// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
namespace cx {
struct AnalyzerInvocation {
    bool available = false;
    Path executable, directory, source;
    Strings arguments;
    string reason;
    string compile_device = "cpu";
    Json data() const;
};
// Construct an independent native semantic emit from an existing argv. No shell
// command, response file, or alternate translation unit is inferred/executed.
AnalyzerInvocation analyzer_semantic_invocation(const Path& executable, const Strings& arguments,
                                                const Path& directory, const Path& source,
                                                const string& compile_device = "cpu");
Json collect_analyzer_semantics(const AnalyzerInvocation&);
Json collect_analyzer_semantics(const Compiler&, const Path& directory, const Path& source,
                                const Strings& arguments, const string& compile_device = "cpu");
}
