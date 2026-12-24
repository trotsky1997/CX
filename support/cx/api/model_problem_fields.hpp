// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/http/problem.hpp>
#include <cx/model.hpp>
#include <algorithm>
#include <concepts>
#include <string_view>
#include <type_traits>
#include <variant>

namespace cx::api::detail {

inline cx::http::ProblemFieldError model_problem_field(
    const cx::model::issue& issue,std::string_view root) {
    std::string path(root);
    for(const auto& segment:issue.loc) std::visit([&](const auto& item) {
        using T=std::remove_cvref_t<decltype(item)>;
        if constexpr(std::same_as<T,std::size_t>) {
            path+="["+std::to_string(item)+"]";
        } else {
            const bool simple=!item.empty() && std::all_of(item.begin(),item.end(),[](unsigned char c) {
                return (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c=='_';
            });
            if(simple) path+=(path.empty()?std::string{}:".")+item;
            else path+="["+cx::json::stringify(cx::json::value(item))+"]";
        }
    },segment);
    return {std::move(path),issue.type,issue.msg};
}

inline void append_model_validation(cx::http::Problem& problem,
                                    const cx::model::validation_error& validation,
                                    std::string_view root) {
    for(const auto& issue:validation.errors) {
        if(issue.type=="input_too_large") {
            problem.status=413;
            problem.title="Content Too Large";
        } else if(problem.status!=413 && (issue.type=="json_invalid" || issue.type=="syntax" ||
                     issue.type=="parse" || issue.type=="invalid_json")) {
            problem.status=400;
            problem.title="Bad Request";
        }
        if(problem.errors.size()<64) problem.errors.push_back(model_problem_field(issue,root));
    }
}

} // namespace cx::api::detail
