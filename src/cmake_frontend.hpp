// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "migration_ir.hpp"

namespace cx::migration::cmake {
enum class Form { raw, quoted, bracket };
struct Argument {
    string text;
    Form form = Form::raw;
    Location at;
};
struct Command {
    string name;
    Location at;
    std::vector<Argument> args;
    size_t end = 0, next = 0;
};
using Code = std::vector<Command>;
using Program = std::shared_ptr<const Code>;
Code parse(const string &, const string &);
struct Piece {
    string value;
    Location at;
    Path dir;
};
using Pieces = std::vector<Piece>;
struct Properties {
    std::map<string, Pieces> values;
    void add(const string &name, const Strings &words, const Location &, const Path &,
             bool before = false);
    void append(const Properties &);
    const Pieces &get(const string &key) const;
};
struct FileSet {
    string name, type, visibility;
    Location at;
    Pieces directories, files;
    Strings resolved_directories, resolved_files;
};
struct Model {
    string name, kind;
    Location at;
    Path dir, binary;
    Properties own, exposed;
    Variables settings;
    std::map<string, FileSet> header_sets;
    Strings header_set_order;
    Strings install;
    Strings order_targets;
    bool exclude = false;
};
struct CustomCommand {
    string id, target, depfile;
    Location at;
    Path source, binary, directory;
    std::vector<Strings> commands;
    std::vector<Location> command_origins;
    Pieces depends;
    Strings outputs;
    bool all = false, verbatim = false, expand_lists = false;
};
struct DeferredFile {
    Location at;
    Path source, binary;
    string output, input, condition = "1";
    bool from_input = false, explicit_newline = false, crlf = false;
};
struct TestCase {
    string exe;
    Test test;
    Path directory;
    Variables raw_properties;
};
struct Function {
    Program code;
    size_t index;
    Strings params;
    Path file;
};
struct Scope {
    Variables vars;
    Properties defaults;
    Path dir, binary, source;
    bool exclude = false;
    Scope *parent = nullptr;
    string value(const string &key, const string &fallback = {}) const;
    void put(const string &key, const string &value);
};
struct Project {
    Context &ctx;
    string profile;
    Variables aliases, cache;
    std::map<string, Model> models;
    std::map<Path, Strings> directory_target_names;
    std::map<Path, Strings> directory_children;
    std::map<Path, Strings> directory_imported_targets;
    std::map<string, CustomCommand> custom;
    std::vector<DeferredFile> deferred_files;
    std::map<string, string> custom_outputs;
    std::map<string, Properties> perFile;
    std::map<string, TestCase> tests;
    std::map<string, Function> functions;
    std::map<Path, Program> programs;
    std::set<Path> guard, active;
    std::set<string> knownPackages, binary_directories;
    Scope top;
    bool testing = false, top_project = false;
    std::optional<Location> module_install;
    int depth = 0;
    explicit Project(Context &, string config);
    enum Action { done, leave, stop, again };
    Action run(Scope &, const Path &, const Location &);
    Action execute(Scope &, const Program &, size_t, size_t);
    void command(Scope &, const Command &, const Strings &);
    bool variables(Scope &, const string &cmd, const Strings &, const Location &);
    bool targets(Scope &, const string &cmd, const Strings &, const Location &);
    bool files(Scope &, const string &cmd, const Strings &, const Location &);
    bool custom_command(Scope &, const string &cmd, const Strings &, const Location &);
    bool packages(Scope &, const string &cmd, const Strings &, const Location &);
    void generate_deferred_files();
    Graph lower_graph();
    std::pair<Target, Target> library(const string &name);
    string resolve(string id, const Location &) const;
    string expr(const string &, const Location &, const string &language = "CXX",
                const string &owner = "", int level = 0);
    string expand(const Scope &, const string &, const Location &, int level = 0);
    Strings arguments(const Scope &, const Command &, std::vector<bool> *quoted = nullptr);
    bool condition(Scope &, const Command &);
    string configured(Scope &, string body, const Location &, bool at_only, bool escape);
};
struct Match {
    size_t start = string::npos, size = 0;
    Strings groups;
    std::vector<bool> present;
};
Match match(const string &pattern, const string &value, const Location &at, Context &ctx);
void save_match(Scope &, const Match &);
bool truth(const string &);
bool boolean(const string &);
bool ident(char c);
bool known(const string &);
Strings list(const string &s, bool empty = false);
void apply_test_labels(Test &, const string &value, bool append);
void apply_directory_includes(Scope &, std::map<string, Model> &, const Strings &, const Location &);
void apply_compile_definition(Usage &, string value, const Location &, bool ordered_raw = false);
void prioritize_source_includes(Target &, const std::map<string, Strings> &);
void capture_current_include_setting(const Scope &, std::map<string, Model> &);
void apply_current_directory_includes(Context &, const Model &, Usage &);
void configure_inline_file(Context &, Scope &, const Strings &, const Location &);
void configure_string(Context &, Scope &, const Strings &, const Location &);
void list_sublist(Scope &, const Strings &, const Location &);
void list_read(Scope &, const Strings &, const Location &);
void list_transform(Scope &, const Strings &, const Location &, Context &);
void list_sort(Scope &, const Strings &, const Location &, Context &);
void string_genex_strip(Scope &, const Strings &, const Location &, Context &);
void string_json_read(Scope &, const Strings &, const Location &, Context &);
Strings evaluate_custom_argv(Project &, const CustomCommand &, const Strings &);
Strings lower_link_options(const string &, const Location &);
void math_expression(Scope &, const Strings &, const Location &);
void string_compare(Scope &, const Strings &, const Location &);
void string_repeat(Scope &, const Strings &, const Location &, Context &);
void string_make_c_identifier(Scope &, const Strings &, const Location &);
void string_hex(Scope &, const Strings &, const Location &, Context &);
void string_ascii(Scope &, const Strings &, const Location &, Context &);
void string_regex_quote(Scope &, const Strings &, const Location &, Context &);
void string_find(Scope &, const Strings &, const Location &);
void string_join(Scope &, const Strings &, const Location &, Context &);
Strings slice(const Strings &, size_t, size_t end = string::npos);
void expect(const Strings &, size_t, const Location &, const string &operation);
void replace_all(string &, std::string_view, std::string_view);
string property_name(const string &);
} // namespace cx::migration::cmake
