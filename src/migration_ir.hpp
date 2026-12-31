// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <algorithm>
#include <functional>
#include "migration_consumer_machine.hpp"
#include <string_view>

namespace cx::migration {

using Variables = std::map<string, string>;
struct Location {
    string file;
    int line = 1, column = 1;
    Json data() const;
    [[noreturn]] void error(string message, string id = "unsupported") const;
};
string lower(string s);
string upper(string s);
Strings split(const string &s, char separator = ';', bool empty = false);
Strings words(std::string_view s, const Location &origin, bool commands = false);
void unique_add(Strings &into, const string &v);
void extend(Strings &into, const Strings &more);
bool credential(const string &text);
int standard(const string &s, const Location &at);
int number(const string &s, const Location &at, int min, int max);
void option(const string &, bool, const Location &);
Strings glob(const Path &root, const string &pattern, bool recurse, bool directories,
             const Location &);

Strings xmake_glob(const Path &root, const string &pattern, bool directories, const Location &);

// All language evaluators produce this representation. No command line or
// shell program is retained in the lowering to the native build schema.
struct Usage {
    Strings flags, defines, includes, system;
    void append(const Usage &other);
    Json data() const;
    bool operator==(const Usage &) const = default;
};
struct Unit {
    string file;
    Location origin;
    Usage options;
    bool c = false;
};
struct Test {
    string label;
    Strings args;
    int timeout = 0;
    Strings labels;
    Location origin;
};
struct GeneratorAction {
    string id, program, directory = ".", depfile;
    Strings arguments, inputs, outputs, depends_on, order_only;
    Variables environment;
    Location origin;
    Json provenance = Json::object();
    bool always = false, restat = false;
    Json data() const;
};
struct Target {
    string name, kind, output;
    Location origin;
    int cpp = 23, c = 17;
    bool gnu = false, gnu_c = false, cpp_for_c = false;
    Usage common;
    std::vector<Unit> units;
    Strings dependencies, order, link, install, artifacts, build_only, auxiliary;
    std::vector<Test> tests;
    std::vector<GeneratorAction> generators;
    Json provenance = Json::array(), imports = Json::object();
    Variables module_interfaces;
    bool named_modules = false;
    Strings precompile_headers, precompile_excluded_sources;
    Json config() const;
    Json data() const;
};
enum class GeneratorBoundary { source, build, outside };
enum class GeneratorObservation { captured, missing, directory, indirect, unobserved };
enum class GeneratorRelation { explicit_input, implicit_input, order_only, validation };
struct GeneratorInput {
    string path, sha256;
    GeneratorBoundary boundary = GeneratorBoundary::outside;
    GeneratorObservation observation = GeneratorObservation::unobserved;
    GeneratorRelation relation = GeneratorRelation::explicit_input;
    Json data() const;
};
struct GeneratorConstraint {
    string configuration, rule, definition;
    Variables manifest_inputs;
    Location origin, rule_origin;
    Strings outputs;
    std::vector<GeneratorInput> inputs;
    Json data() const;
};
struct Graph {
    string profile;
    std::map<string, Target> targets;
    Strings roots;
    Variables aliases;
    std::vector<GeneratorConstraint> generator_constraints;
    std::vector<GeneratorAction> generators;
    Json data() const;
};
struct Context {
    const Options &opts;
    Path root, build;
    string entry, language, version, project;
    Variables overrides, import_keys;
    // A registry package behaves like a subproject. Keep target-specific
    // decisions separate from the host running the interpreter.
    ConsumerMachine consumer;
    Variables selections;
    Json imports = Json::object();
    void imported(Target &, const string &source, const Location &) const;
    Json sources = Json::object(), external = Json::object(), generated = Json::object(),
         globs = Json::array(), probes = Json::object();
    Strings notes;
    // Future action outputs are paths, not configuration-time file contents.
    std::set<string> declared_outputs, virtual_directories;
    unsigned long long bytes = 0, operations = 0;
    explicit Context(const Path &directory, const Options &opt);
    void tick(const Location &, std::size_t cost = 1);
    bool available(const Path &candidate, const Location &, bool directory = false);
    string file(const Path &dir, const string &name, const Location &at,
                bool directory = false) const;
    string name(const Path &file) const;
    string load(const Path &, const Location &, bool raw_bytes = false);
    GeneratorInput generator_input(const string &, GeneratorRelation, const Location &);
    void emit(const string &relative, const string &body, const Location &);
    void make_directory(const Path &, const Location &);
    string declare_output(const Path &base, const string &, const Location &);
    void note(const string &text) { unique_add(notes, text); }
};
std::vector<Graph> evaluate_profiles(Context &ctx, const Strings &profiles,
                                     const std::function<Graph(const string &)> &evaluate);
std::vector<Graph> parse_cmake(Context &);
std::vector<Graph> parse_ninja(Context &);
std::vector<Graph> parse_xmake(Context &);
Json generator_constraints(const std::vector<Graph> &);
Json generated_action_specification(const Graph &, const Json &overrides);
void record_candidate_origin(Json &, const Json &target, const string &profile);
void record_candidate_test(Json &tests, const string &key, const Json &test,
                           const string &target, const string &profile);
void collect_candidate_action_material(const Path &, const Json &native,
                                       const std::set<string> &outputs, const Json &configured,
                                       std::set<string> &inputs, std::set<string> &directories);
Json materialize_candidate_directories(const Path &source, const Path &stage,
                                       const std::set<string> &directories,
                                       const std::set<string> &action_outputs, Json &probes,
                                       const std::set<string> &virtual_directories = {});
int compile(const Path &source, const Options &opt);
} // namespace cx::migration
