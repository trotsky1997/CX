#pragma once
#include "cx.hpp"
namespace cx {
string case_directory(const Options &);
std::pair<Path, Strings> job_command(const Path &, const Strings &, const Path &, const Options &,
                                     const Path &session = {});
inline bool list_tests(const Options &o) { return o.command == "test" && o.action == "list"; }
struct TestImports {
    string source;
    Strings direct;
    std::set<string> reachable;
};
bool selected_test(const Node &, const string &, const Options &, const std::set<string> &);

struct Suite {
    const Plan &plan;
    const Options &opt;
    Json results = Json::object(), coverage = Json::object();
    Json selection = Json::object(), imports = Json::object(), measurement, baseline;
    Json unit_runners = Json::object();
    Suite(const Plan &, const Options &, const Compiler &);
    int passed = 0, failed = 0, skipped = 0;
    void run(const Node &, const string &test, const Path &exe, const string &build_key,
             const TestImports &scope = {});
    void run_native(const Node &, const Path &, const string &);
    void run_cx_test(const Node&, const string&, const Path&, const string&, const TestImports&);
    void report_coverage(const Path &object, const Path &src);
    int finish(const string &source_input_id = {}, const Json* build=nullptr);
};
void dispatch_header(const Plan &, const Node &, const Compiler &, const Options &, const Path &);
Json measure_backends(const Plan &, const Node &, const Compiler &, const Options &, const Path &);
int launch(const Path &, const Options &, const Path &root, const Json &summary);
} // namespace cx
