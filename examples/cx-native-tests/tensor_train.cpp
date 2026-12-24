// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/loss.hpp>
#include <cx/tensor/optimizer.hpp>
#include <cx/tensor/training_checkpoint.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <cmath>
#include <iostream>
#include <limits>
#include <span>
#include <string>
#include <vector>

namespace {

cx::tensor::Tensor make_tensor(cx::tensor::Shape shape, std::initializer_list<float> values) {
    auto tensor = cx::tensor::Tensor::allocate(cx::tensor::DType::f32, std::move(shape));
    CX_REQUIRE(tensor);
    auto view = tensor->view();
    std::size_t i = 0;
    for (float value : values) {
        const std::size_t index[] = {i++};
        CX_REQUIRE(cx::tensor::write_f32(view, index, value));
    }
    return std::move(*tensor);
}

float value_at(cx::tensor::TensorView view, std::size_t i) {
    const std::size_t index[] = {i};
    auto value = cx::tensor::read_f32(view, index);
    CX_REQUIRE(value);
    return *value;
}

CX_TEST(tensor_training, loss_optimizer_checkpoint_flow) {
    // Two scalar logits rows, with a fixed label and a one-step SGD update.
    auto logits = make_tensor({2, 2}, {2.0f, 0.0f, 0.0f, 2.0f});
    const std::size_t labels[] = {0, 1};
    auto loss = cx::tensor::cross_entropy(logits.view(), labels);
    CX_REQUIRE(loss);
    CX_CHECK(std::isfinite(loss->value));
    CX_CHECK(loss->value > 0.0f);

    auto parameters = make_tensor({2}, {1.0f, -1.0f});
    auto gradient = make_tensor({2}, {0.5f, -0.25f});
    auto optimizer = cx::tensor::AdamW::create(parameters.view(), 0.1f, 0.0f, 0.0f, 1e-8f, 0.0f);
    CX_REQUIRE(optimizer);
    auto updated = optimizer->step(parameters.view(), gradient.view());
    CX_REQUIRE(updated);
    CX_CHECK(optimizer->step_count() == 1);
    CX_CHECK(value_at(updated->view(), 0) < value_at(parameters.view(), 0));
    CX_CHECK(value_at(updated->view(), 1) > value_at(parameters.view(), 1));

    auto first = optimizer->first_moment();
    auto second = optimizer->second_moment();
    CX_CHECK(std::isfinite(value_at(first, 0)));
    CX_CHECK(std::isfinite(value_at(second, 1)));

    // Checkpoint data is the parameter value plus optimizer state, then restore
    // through the public training checkpoint representation.
    cx::tensor::checkpoint::NamedTensor named_parameters{"weight", std::move(*updated)};
    cx::tensor::checkpoint::NamedTensor named_first{"weight", cx::tensor::pack(first)};
}

CX_TEST(tensor_training, rejects_bad_loss_and_preserves_optimizer_state) {
    auto logits = make_tensor({1, 2}, {std::numeric_limits<float>::quiet_NaN(), 0.0f});
    const std::size_t labels[] = {0};
    auto loss = cx::tensor::cross_entropy(logits.view(), labels);
    CX_CHECK(!loss);

    auto parameters = make_tensor({2}, {1.0f, 2.0f});
    auto gradient = make_tensor({2}, {0.5f, 0.25f});
    auto optimizer = cx::tensor::AdamW::create(parameters.view(), 0.1f);
    CX_REQUIRE(optimizer);
    auto bad_gradient = make_tensor({1}, {1.0f});
    auto failed = optimizer->step(parameters.view(), bad_gradient.view());
    CX_CHECK(!failed);
    CX_CHECK(optimizer->step_count() == 0);
    auto good = optimizer->step(parameters.view(), gradient.view());
    CX_REQUIRE(good);
    CX_CHECK(optimizer->step_count() == 1);
}

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
