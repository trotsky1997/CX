// SPDX-License-Identifier: Apache-2.0
#define CX_TENSOR_IPC_MODEL_ONLY
#include "../examples/tensor-ipc/main.cpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}
}

int main() {
    using namespace tensor_ipc;
    const Request input{2, 3, 2, {1, -2, 3, 4, 0.5F, -1}, {2, 1, -1, 3, 0.5F, 2}};
    auto parsed = parse_request(to_json(input));
    require(parsed.has_value(), "Valid request rejected");
    auto product = reference_product(*parsed);
    require(product.has_value(), "Reference product failed");
    require(product->rows == 2 && product->cols == 2, "Wrong output shape");
    const std::vector<float> expected{5.5F, 1, 7.5F, 3.5F};
    require(product->values == expected, "Wrong matrix product");
    auto decoded = parse_reply(to_json(*product));
    require(decoded && decoded->values == expected, "Reply round trip failed");

    auto j = to_json(input);
    j["inner"] = 0;
    require(!parse_request(j), "Zero dimension accepted");
    j["inner"] = max_dim + 1;
    require(!parse_request(j), "Oversized dimension accepted");
    j["inner"] = -1;
    require(!parse_request(j), "Negative dimension accepted");
    j["inner"] = 3.0;
    require(!parse_request(j), "Floating dimension accepted");
    j = to_json(input);
    j["left"].erase(j["left"].begin());
    require(!parse_request(j), "Short vector accepted");
    j = to_json(input);
    j["right"][0] = "bad";
    require(!parse_request(j), "Non-number accepted");
    j["right"][0] = std::numeric_limits<double>::infinity();
    require(!parse_request(j), "Infinity accepted");
    j["right"][0] = std::numeric_limits<double>::quiet_NaN();
    require(!parse_request(j), "NaN accepted");
    j["right"][0] = std::numeric_limits<double>::max();
    require(!parse_request(j), "Out-of-range f32 accepted");
    require(!parse_request(Json::object()), "Missing fields accepted");
    require(!parse_reply(Json{{"rows", 1}, {"cols", 2}, {"values", {1}}}), "Invalid reply accepted");

    const Request scalar{1, 1, 1, {3}, {-2}};
    auto scalar_product = reference_product(scalar);
    require(scalar_product && scalar_product->values == std::vector<float>{-6}, "Scalar product failed");
    const float largest = std::numeric_limits<float>::max();
    require(!reference_product(Request{1, 1, 1, {largest}, {2}}), "Overflow accepted");
    require(!reference_product(Request{2, 2, 1, {1}, {1, 2}}), "Invalid direct request accepted");
    return 0;
}
