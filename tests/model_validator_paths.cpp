// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cassert>
#include <iostream>
#include <vector>
using namespace cx::model;
struct Row {
    int value;
    static constexpr auto cx_fields() { return fields(field<&Row::value>("value")); }
};
struct Batch {
    std::vector<Row> rows;
    static constexpr auto cx_fields() { return fields(field<&Batch::rows>("rows")); }
    static void cx_validate(const Batch& batch, issues& report) {
        for (std::size_t i = 0; i < batch.rows.size(); ++i)
            if (batch.rows[i].value < 0)
                report.add_at({std::string("rows"), i, std::string("value")}, "negative", "Negative entry");
        if (batch.rows.size() == 2 && batch.rows[0].value == batch.rows[1].value)
            report.add("rows", "duplicates", "Values differ");
    }
};
struct Envelope {
    Batch batch;
    static constexpr auto cx_fields() { return fields(field<&Envelope::batch>("batch")); }
};
int main() {
    constexpr auto invalid = R"({"batch":{"rows":[{"value":-1},{"value":-1}]}})";
    auto report = validate_json<Envelope>(invalid);
    assert(!report && report.error().errors.size() == 3);
    const auto& errors = report.error().errors;
    assert(errors[0].type == "negative");
    assert(errors[0].loc == location({std::string("batch"),std::string("rows"),std::size_t(0),std::string("value")}));
    assert(errors[1].loc == location({std::string("batch"),std::string("rows"),std::size_t(1),std::string("value")}));
    assert(errors[2].type == "duplicates" && errors[2].loc == location({std::string("batch"),std::string("rows")}));
    auto limited = validate_json<Envelope>(invalid, {.max_errors=1});
    assert(!limited && limited.error().truncated && limited.error().errors.size() == 1);
    assert(limited.error().errors[0].loc == errors[0].loc);
    auto wrong_type = validate_json<Envelope>(R"({"batch":{"rows":[{"value":"bad"},{"value":-1}]}})");
    assert(!wrong_type && wrong_type.error().errors.size() == 1 && wrong_type.error().errors[0].type == "int_type");
    auto valid = validate_json<Envelope>(R"({"batch":{"rows":[{"value":1},{"value":2}]}})");
    assert(valid && dump_json(*valid));
    valid->batch.rows[1].value = -2;
    auto encode = dump_json(*valid);
    assert(!encode && encode.error().errors.size() == 1 && encode.error().errors[0].loc == errors[1].loc);
    std::cout << "PASS model validator relative typed paths, budget and restoration\n";
}
