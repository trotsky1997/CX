// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/test_unit.hpp>
#include <iostream>

namespace test_cpp2_demo {
inline bool populate(cx::test::Registry& tests) {
    return tests.add_function("cpp2","arithmetic",[](cx::test::Context& context) {
        context.require(6*7==42,"arithmetic result");
    });
}
inline int report(const cx::test::RunResult& result) {
    std::cout<<cx::test::format_report(result,cx::test::ReportFormat::json);
    return result.exit_code();
}
}
