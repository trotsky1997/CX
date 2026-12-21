#pragma once
#include "cx.hpp"

namespace cx {
inline constexpr char cpp2_language[] = "cx.cpp2/1";
// Select the language before dependency and safety policies are combined.
void select_cpp2(Node &);

// The translator records physical lines separately for each generated file.
// A row with no provenance cannot be mapped by guessing from nearby rows.
struct Cpp2SourceMap {
    Path source;
    string source_hash;
    std::map<unsigned, unsigned> lines;
};
using Cpp2Maps = std::map<Path, Cpp2SourceMap>;
struct Cpp2Translation;
void register_cpp2(const Options &, const Cpp2Translation &, const Path &cwd);
// Report the user's input and the actual compiler input separately. Compiler
// databases must always describe replayable C++ invocations.
struct Cpp2Translation {
    Path source, generated, include;
    string key;
    Json data;
    Cpp2Maps locations;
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
