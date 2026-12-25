// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/test_unit.hpp>
#include <iostream>

namespace test_cpp2_demo {
inline bool populate(cx::test::Registry& tests) {
    if (!tests.add_function("cpp2","arithmetic",[](cx::test::Context& context) {
        context.require(6*7==42,"arithmetic result");
    })) return false;
    // Keep decoded parameter values alive after the caller's vector is gone.
    std::vector<cx::test::ParameterCase<std::string>> values;
    values.emplace_back("greeting",std::string("owned greeting"));
    return cx::test::add_parameterized<std::string>(tests,"cpp2","owned-parameter",std::move(values),
        [](cx::test::Context& context,const std::string& value){
            context.check(value=="owned greeting","registered owned string");
        });
}
inline int report(const cx::test::RunResult& result) {
    std::cout<<cx::test::format_report(result,cx::test::ReportFormat::json);
    return result.exit_code();
}
}
