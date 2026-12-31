// SPDX-License-Identifier: Apache-2.0
// Read-only project discovery and package evaluation using the production model.
#include "manifest.hpp"
#include "project_model_work.hpp"
#include <cstdio>

using namespace cx;
namespace {
struct Request {
    string target = "linux-x64", experiment, member;
    Strings features;
    int edition = 0;
};

Json inspect(const Path &where, const Request &request) {
    ProjectModelScope scope(true);
    Project project(where);
    const auto &member = request.member.empty() ? project.current : request.member;
    const auto platform = machine(request.target);
    const auto evaluate = [&] {
        return project.package(member, platform, request.edition, request.experiment, request.features);
    };
    const auto config = evaluate();
    if (evaluate() != config || scope.work().packageEvaluations != 1 || scope.work().packageCacheHits != 1)
        fail("test", "package cache did not reuse the evaluated configuration");
    Json directories = Json::object();
    for (const auto &item : project.dirs)
        directories[item.first] = u8(item.second.lexically_relative(project.root));
    auto work = scope.work().report();
    work.erase("elapsedNs");
    return {{"current", project.current}, {"member", member}, {"multi", project.multi},
            {"members", directories}, {"configuration", config}, {"work", work}};
}
}

int main(int argc, char **argv) {
    Request request;
    int next = 1;
    for (; next + 1 < argc; next += 2) {
        const string option = argv[next];
        const string value = argv[next + 1];
        if (option == "--target")
            request.target = value;
        else if (option == "--member")
            request.member = value;
        else if (option == "--feature")
            request.features.push_back(value);
        else if (option == "--experiment")
            request.experiment = value;
        else if (option == "--cpp") {
            if (value == "20") request.edition = 20;
            else if (value == "23") request.edition = 23;
            else if (value == "26") request.edition = 26;
            else if (value == "29") request.edition = 29;
            else return 2;
        } else break;
    }
    if (next == argc || string(argv[next]).starts_with("--"))
        return 2;
    bool success = true;
    for (; next < argc; ++next) {
        Json row = {{"path", argv[next]}};
        try {
            row["result"] = inspect(path(argv[next]), request);
        } catch (const ManifestProblem &problem) {
            row["error"] = problem.diagnostic;
            success = false;
        } catch (const internal::Failure &error) {
            row["error"] = {{"code", error.code}, {"message", error.what()}};
            if (!error.diagnostics.empty())
                row["error"]["diagnostics"] = error.diagnostics;
            success = false;
        }
        const auto line = row.dump() + "\n";
        if (std::fwrite(line.data(), 1, line.size(), stdout) != line.size())
            return 3;
    }
    return std::fflush(stdout) ? 3 : success ? 0 : 1;
}
