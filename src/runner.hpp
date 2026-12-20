#pragma once
#include "cx.hpp"
namespace cx {
string case_directory(const Options &);
std::pair<Path, Strings> job_command(const Path &, const Strings &, const Path &, const Options &,
                                     const Path &session = {});
struct Suite {
    const Plan &plan;
    const Options &opt;
    Json results = Json::object(), coverage = Json::object();
    Json selection = Json::object(), measurement, baseline;
    Suite(const Plan &, const Options &, const Compiler &);
    int passed = 0, failed = 0, skipped = 0;
    void run(const Node &, const string &test, const Path &exe, const string &build_key);
    void report_coverage(const Path &object, const Path &src);
    int finish();
};
void dispatch_header(const Plan &, const Node &, const Compiler &, const Options &, const Path &);
Json measure_backends(const Plan &, const Node &, const Compiler &, const Options &, const Path &);
int launch(const Path &, const Options &, const Path &root, const Json &summary);
} // namespace cx
