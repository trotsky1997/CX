#pragma once
#include "cx.hpp"

namespace cx {
// Report the user's input and the actual compiler input separately. Compiler
// databases must always describe replayable C++ invocations.
struct Cpp2Translation {
    Path source, generated, include;
    string key;
    Json data;
    void describe(Json &unit) const;
};

class Cppfront {
    Path executable, include;
    Json identity;
    void locate(const Path &root);
    void probe();

  public:
    Json inspect(const Path &root, const Json &config, bool execute);
    std::shared_ptr<Cpp2Translation> translate(const Path &root, const Path &base, const Node &node,
                                               const Path &source, const Path &cwd,
                                               const Strings &flags, bool force);
};
int cppfront_command(const Options &);
} // namespace cx
