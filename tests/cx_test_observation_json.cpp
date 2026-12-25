// SPDX-License-Identifier: Apache-2.0
#include "../src/cx_test_runner.hpp"
#include <cassert>
#include <string_view>

int main() {
    using namespace cx;
    for (std::string_view invalid : {"", "{", "ordinary non-JSON output"}) {
        const auto out = cx_test_observation(invalid, 124, "project/unit");
        assert(out.report.is_null() && out.cases.empty());
        assert(out.problem == "cx-test executable did not return one JSON result object");
        assert(out.passed == 0 && out.failed == 0 && out.skipped == 0);
        const Json parent{{"report", out.report}, {"exitCode", 124}, {"problem", out.problem}};
        const auto roundtrip = Json::parse(parent.dump(), nullptr, false);
        assert(roundtrip.is_object() && roundtrip.at("report").is_null());
        assert(roundtrip.at("exitCode") == 124);
    }
    // Valid structured data with a wrong shape still belongs to diagnostics.
    const auto object = cx_test_observation("{\"message\":\"partial\"}", 1, "project/unit");
    assert(object.report.is_object() && object.report.at("message") == "partial");
    assert(!object.problem.empty() && object.cases.empty());
    const auto scalar = cx_test_observation("42", 1, "project/unit");
    assert(scalar.report == 42 && !scalar.problem.empty() && scalar.cases.empty());
}
