// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cassert>
#include <chrono>
#include <iostream>
#include <limits>
using namespace cx::model;
struct Timing {
    std::chrono::milliseconds delay;
    static constexpr auto cx_fields() { return fields(field<&Timing::delay>("delay").range(0,10000)); }
};
int main() {
    auto duration = validate_json<std::chrono::milliseconds>("-123");
    assert(duration && duration->count() == -123);
    assert(dump_json(*duration).value() == "-123");
    auto model = validate_json<Timing>(R"({"delay":1500})");
    assert(model && model->delay.count() == 1500);
    assert(dump_json(*model).value() == R"({"delay":1500})");
    auto high = validate_json<Timing>(R"({"delay":10001})");
    assert(!high && high.error().errors[0].type == "less_than_equal");
    assert(high.error().errors[0].loc == location({std::string("delay")}));
    model->delay = std::chrono::milliseconds(-1);
    auto low = dump_json(*model);
    assert(!low && low.error().errors[0].type == "greater_than_equal");
    auto fractional = validate_json<std::chrono::milliseconds>("1.5");
    assert(!fractional && fractional.error().errors[0].type == "int_type");
    auto coerce = validate_json<std::chrono::milliseconds>(R"("42")", {.types=typing::coerce});
    assert(coerce && coerce->count() == 42);
    using Seconds = std::chrono::duration<double>;
    auto seconds = validate_json<Seconds>("1.5");
    assert(seconds && seconds->count() == 1.5 && dump_json(*seconds));
    assert(!dump_json(Seconds(std::numeric_limits<double>::infinity())));
    auto schema_ = schema_json<std::chrono::milliseconds>();
    assert(schema_.find("\"x-cx-duration-period\"") != std::string::npos);
    assert(schema_.find("\"numerator\":1") != std::string::npos);
    assert(schema_.find("\"denominator\":1000") != std::string::npos);
    auto field_schema = schema_json<Timing>();
    assert(field_schema.find("\"minimum\":0") != std::string::npos);
    assert(field_schema.find("\"maximum\":10000") != std::string::npos);
    std::cout << "PASS chrono duration typed JSON count, period schema and bounds\n";
}
