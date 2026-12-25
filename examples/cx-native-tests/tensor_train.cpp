// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/loss.hpp>
#include <cx/tensor/optimizer.hpp>
#include <cx/tensor/training_checkpoint.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <array>
#include <cmath>
#include <iomanip>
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
    const auto& sizes = tensor->shape();
    CX_REQUIRE(!sizes.empty());
    std::size_t elements=1;
    for (auto n:sizes) elements*=n; // only small caller-owned fixtures
    CX_REQUIRE(values.size()==elements);
    cx::tensor::Shape index(sizes.size(),0);
    for (float value : values) {
        CX_REQUIRE(cx::tensor::write_f32(view, index, value));
        for (std::size_t k=index.size(); k>0; --k) {
            if (++index[k-1]<sizes[k-1]) break;
            index[k-1]=0;
        }
    }
    return std::move(*tensor);
}

float value_at(cx::tensor::TensorView view, std::size_t i) {
    const std::size_t index[] = {i};
    auto value = cx::tensor::read_f32(view, index);
    CX_REQUIRE(value);
    return *value;
}

CX_TEST("tensor_training", "loss_optimizer_checkpoint_flow") {
    // Two logits rows with fixed class labels and one AdamW update.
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
    using cx::tensor::checkpoint::NamedTensorView;
    const std::array parameters_map{NamedTensorView{"weight", updated->view()}};
    const std::array gradients_map{NamedTensorView{"weight", gradient.view()}};
    const std::array first_map{NamedTensorView{"weight", first}};
    const std::array second_map{NamedTensorView{"weight", second}};
    auto image = cx::tensor::training_checkpoint::save(
        {"1",parameters_map,gradients_map,first_map,second_map});
    CX_REQUIRE(image);
    CX_CHECK(image->size()>0);
    auto restored = cx::tensor::training_checkpoint::load(image->bytes());
    CX_REQUIRE(restored);
    CX_CHECK(restored->step=="1");
    CX_REQUIRE(restored->parameters.size()==1 && restored->gradients.size()==1 &&
               restored->first_moments.size()==1 && restored->second_moments.size()==1);
    auto compare = [](const auto& map,cx::tensor::TensorView original) {
        CX_CHECK(map.front().name=="weight");
        const auto& saved=map.front().tensor;
        CX_CHECK(saved.dtype()==original.dtype());
        CX_CHECK(saved.shape()==original.shape());
        CX_CHECK(value_at(saved.view(),0)==value_at(original,0));
        CX_CHECK(value_at(saved.view(),1)==value_at(original,1));
    };
    compare(restored->parameters, updated->view());
    compare(restored->gradients, gradient.view());
    compare(restored->first_moments, first);
    compare(restored->second_moments, second);
    std::cout << std::setprecision(9) << "loss:" << loss->value
              << ";update:" << value_at(updated->view(),0) << "," << value_at(updated->view(),1)
              << ";step:" << optimizer->step_count() << ";checkpoint-step:" << restored->step
              << ";moments:" << value_at(restored->first_moments.front().tensor.view(),0)
              << "," << value_at(restored->first_moments.front().tensor.view(),1)
              << "," << value_at(restored->second_moments.front().tensor.view(),0)
              << "," << value_at(restored->second_moments.front().tensor.view(),1)
              << ";groups:" << restored->parameters.size() << "," << restored->gradients.size()
              << "," << restored->first_moments.size() << "," << restored->second_moments.size()
              << ";image-bytes:" << image->size() << ";";
}

CX_TEST("tensor_training", "rejects_bad_loss_and_preserves_optimizer_state") {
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
    std::cout << "invalid-loss:" << !loss << ";bad-step:" << !failed
              << ";retained-step:" << optimizer->step_count() << ";";
    auto good = optimizer->step(parameters.view(), gradient.view());
    CX_REQUIRE(good);
    CX_CHECK(optimizer->step_count() == 1);
    std::cout << "good-step:" << optimizer->step_count() << ";";
}

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
