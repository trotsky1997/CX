// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cassert>
#include <bitset>
#include <iostream>
#include <vector>
using namespace cx::model;
int main() {
    auto value = validate_json<std::bitset<5>>(R"("10010")");
    assert(value && value->test(4) && value->test(1) && !value->test(0));
    assert(dump_json(*value).value() == R"("10010")");
    auto zero = validate_json<std::bitset<0>>(R"("")");
    assert(zero && dump_json(*zero).value() == R"("")");
    auto nonempty = validate_json<std::bitset<0>>(R"("1")");
    assert(!nonempty && nonempty.error().errors[0].type == "bitset_size");
    auto short_ = validate_json<std::bitset<5>>(R"("1010")");
    assert(!short_ && short_.error().errors[0].type == "bitset_size");
    auto long_ = validate_json<std::bitset<5>>(R"("101010")");
    assert(!long_ && long_.error().errors[0].type == "bitset_size");
    auto wrong = validate_json<std::bitset<5>>("10010");
    assert(!wrong && wrong.error().errors[0].type == "string_type");
    auto bad = validate_json<std::vector<std::bitset<3>>>(R"(["101","1x1"])");
    assert(!bad && bad.error().errors[0].type == "bitset_digit");
    assert(bad.error().errors[0].offset == 1 && bad.error().errors[0].loc == location({std::size_t(1)}));
    auto newline = validate_json<std::bitset<3>>(R"("10\n")");
    assert(!newline && newline.error().errors[0].type == "bitset_digit");
    std::bitset<128> large;
    large.set(127);
    large.set(0);
    auto wire = dump_json(large);
    assert(wire && validate_json<std::bitset<128>>(*wire).value() == large);
    auto schema_ = schema_json<std::bitset<5>>();
    assert(schema_.find("\"minLength\":5") != std::string::npos);
    assert(schema_.find("\"maxLength\":5") != std::string::npos);
    assert(schema_.find("[^01]") != std::string::npos);
    std::cout << "PASS std::bitset fixed-width typed JSON string and indexed diagnostics\n";
}
