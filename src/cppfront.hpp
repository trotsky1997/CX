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

struct Cpp2CompileEvidence {
    Json unit, inputs;
    Strings translation_arguments;
    std::shared_ptr<const Cpp2Translation> translation;
};
struct InputSearchObservation;
Json index_include_names(const Path &source, const Path &cwd, const Strings &arguments);
// A current successful CXC build can lend its exact generated products to one
// read-only Clang index. Translation receipts and user JSON cannot create this.
class Cpp2IndexReplay {
    struct State;
    std::shared_ptr<const State> state;
    explicit Cpp2IndexReplay(std::shared_ptr<const State>);
    friend std::shared_ptr<const Cpp2IndexReplay>
    seal_cpp2_index(const Plan &, const Compiler &, const Options &, const Json &,
                   const Json &, const string &, const Json &,
                   const InputSearchObservation &, const Json &,
                   const std::vector<Cpp2CompileEvidence> &);

  public:
    void validate() const;
    std::shared_ptr<const Cpp2Translation> translation(const Plan &, const string &package,
                                                     const string &label, const Path &source,
                                                     const Path &cwd, const Strings &) const;
    const Json &workspace_inputs() const;
    void map_location(const Json &unit, Json &row) const;
    Json provenance() const;
    const string &identity() const;
};
std::shared_ptr<const Cpp2IndexReplay>
seal_cpp2_index(const Plan &, const Compiler &, const Options &, const Json &summary,
               const Json &workspace_inputs, const string &namespace_id,
               const Json &compilation_inputs,
               const InputSearchObservation &,
               const Json &include_namespaces,
               const std::vector<Cpp2CompileEvidence> &);

class Cppfront {
    Path compiler, executable, include;
    Json identity;
    void locate(const Path &root);
    void probe();

  public:
    explicit Cppfront(const Compiler *cc = nullptr)
        : compiler(cc && cc->family == "cxc" && cc->target_root.empty() ? cc->exe : Path{}) {}
    explicit Cppfront(Path cxc) : compiler(std::move(cxc)) {}
    Json inspect(const Path &root, const Json &config, bool execute);
    std::shared_ptr<Cpp2Translation> translate(const Path &root, const Path &base, const Node &node,
                                               const Path &source, const Path &cwd,
                                               const Strings &flags, bool force);
};
int cppfront_command(const Options &);
} // namespace cx
