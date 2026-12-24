// SPDX-License-Identifier: Apache-2.0
#include <cx/api/model_validation.hpp>

namespace cx::api {

cx::http::Problem model_validation_problem(const ModelIssues& issues) {
    cx::http::Problem problem;
    problem.status = 422;
    problem.title = "Unprocessable Content";
    problem.errors.reserve(issues.size() < 64 ? issues.size() : 64);
    for (const auto& issue : issues) {
        if (problem.errors.size() == 64) break;
        problem.errors.push_back({issue.path, issue.code, issue.message});
    }
    return problem;
}

} // namespace cx::api
