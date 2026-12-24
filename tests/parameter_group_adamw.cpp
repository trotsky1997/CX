// SPDX-License-Identifier: Apache-2.0
// Standalone source-only test. Link against the tensor library and the new
// parameter_group_adamw.cpp, using the project's normal C++20 test settings.
#include <cx/tensor/parameter_group_adamw.hpp>

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <utility>

using namespace cx::tensor;

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
Tensor scalar(float value) {
    auto result = Tensor::allocate(DType::f32, {1});
    auto tensor = std::move(result).value();
    auto written = write_f32(tensor.view(), std::array<std::size_t, 1>{0}, value);
    written.value();
    return tensor;
}
float value(TensorView tensor) {
    return read_f32(tensor, std::array<std::size_t, 1>{0}).value();
}
bool near(float a, float b) { return std::fabs(a - b) < 0.00001f; }

std::vector<AdamWGroupConfig> configs() {
    return {{"fast", {"a"}, 0.1f, 0.0f}, {"slow", {"b"}, 0.01f, 0.1f}};
}
ParameterGroupAdamW make_optimizer() {
    std::vector<checkpoint::NamedTensor> parameters;
    parameters.push_back({"a", scalar(1.0f)});
    parameters.push_back({"b", scalar(1.0f)});
    return ParameterGroupAdamW(configs(), std::move(parameters));
}
void test_groups_and_restore() {
    auto optimizer = make_optimizer();
    auto gradient = scalar(1.0f);
    std::vector<AdamWGradient> gradients{{"b", std::as_const(gradient).view()},
                                        {"a", std::as_const(gradient).view()}};
    optimizer.step(gradients);
    require(optimizer.step_count() == 1, "step count");
    require(near(value(optimizer.parameter("a")), 0.9f), "fast rate");
    require(near(value(optimizer.parameter("b")), 0.989f), "slow rate and decay");
    auto saved = optimizer.checkpoint();
    require(saved.step == "1" && saved.first_moments.size() == 2 &&
            saved.second_moments.size() == 2, "named checkpoint");
    auto restored = ParameterGroupAdamW::restore(configs(), std::move(saved));
    optimizer.step(gradients);
    restored.step(gradients);
    require(restored.step_count() == 2, "restored step count");
    require(near(value(optimizer.parameter("a")), value(restored.parameter("a"))) &&
            near(value(optimizer.parameter("b")), value(restored.parameter("b"))),
            "restored moments and parameters");
}
void test_transaction() {
    auto optimizer = make_optimizer();
    auto reference = make_optimizer();
    auto gradient = scalar(1.0f);
    auto wrong_result = Tensor::allocate(DType::f32, {2});
    auto wrong = std::move(wrong_result).value();
    std::vector<AdamWGradient> good{{"a", std::as_const(gradient).view()},
                                   {"b", std::as_const(gradient).view()}};
    auto bad = good;
    bad[1].gradient = std::as_const(wrong).view();
    bool failed = false;
    try { optimizer.step(bad); }
    catch (const std::exception&) { failed = true; }
    require(failed, "shape failure reported");
    require(optimizer.step_count() == 0 && near(value(optimizer.parameter("a")), 1.0f) &&
            near(value(optimizer.parameter("b")), 1.0f), "rollback parameters");
    optimizer.step(good);
    reference.step(good);
    optimizer.step(good);
    reference.step(good);
    require(near(value(optimizer.parameter("a")), value(reference.parameter("a"))) &&
            near(value(optimizer.parameter("b")), value(reference.parameter("b"))),
            "rollback moments");
}
} // namespace

int main() {
    try {
        test_groups_and_restore();
        test_transaction();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
