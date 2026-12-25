// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cassert>
#include <complex>
#include <iostream>
#include <limits>
#include <vector>
using namespace cx::model;
struct Signal {
    std::complex<double> coefficient;
    static constexpr auto cx_fields() { return fields(field<&Signal::coefficient>("coefficient")); }
};
int main() {
    auto model = validate_json<Signal>(R"({"coefficient":[1.25,-2.5]})");
    assert(model && model->coefficient == std::complex<double>(1.25,-2.5));
    auto wire = dump_json(*model);
    assert(wire && validate_json<Signal>(*wire).value().coefficient == model->coefficient);
    auto wrong = validate_json<Signal>(R"({"coefficient":[true,"bad"]})");
    assert(!wrong && wrong.error().errors.size() == 2);
    assert(wrong.error().errors[0].type == "float_type");
    assert(wrong.error().errors[0].loc == location({std::string("coefficient"),std::size_t(0)}));
    assert(wrong.error().errors[1].loc == location({std::string("coefficient"),std::size_t(1)}));
    auto short_ = validate_json<std::complex<float>>("[1]");
    assert(!short_ && short_.error().errors[0].type == "array_size");
    auto long_ = validate_json<std::complex<float>>("[1,2,3]");
    assert(!long_ && long_.error().errors[0].type == "array_size");
    auto limit = validate_json<std::complex<float>>("[1,2]", {.max_items=1});
    assert(!limit && limit.error().errors[0].type == "collection_limit");
    assert(!dump_json(std::complex<float>{1,2}, {.max_items=1}));
    auto nonfinite = dump_json(std::vector<std::complex<double>>{{1,2},{3,std::numeric_limits<double>::infinity()}});
    assert(!nonfinite && nonfinite.error().errors[0].type == "finite_number");
    assert(nonfinite.error().errors[0].loc == location({std::size_t(1),std::size_t(1)}));
    auto float_ = validate_json<std::complex<float>>("[3.5,4.25]");
    assert(float_ && float_->real() == 3.5f && float_->imag() == 4.25f);
    auto schema_ = schema<std::complex<double>>();
    assert(schema_.at("type").string() == "array");
    assert(schema_.at("items").at("type").string() == "number");
    auto text = schema_json<std::complex<double>>();
    assert(text.find("\"minItems\":2") != std::string::npos);
    assert(text.find("\"maxItems\":2") != std::string::npos);
    std::cout << "PASS std::complex float/double typed JSON ordered components and range diagnostics\n";
}
