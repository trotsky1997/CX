#include <cx/tensor/training_checkpoint.hpp>

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace cx::tensor;

checkpoint::NamedTensorView named(std::string_view name, TensorView tensor) {
    return {std::string(name), tensor};
}

void training_checkpoint_roundtrip_preserves_groups_names_and_types() {
    auto parameter = Tensor::zeros(DType::f32, Shape{2});
    auto gradient = Tensor::zeros(DType::f16, Shape{2});
    auto first_moment = Tensor::zeros(DType::f32, Shape{2});
    auto second_moment = Tensor::zeros(DType::u8, Shape{2});
    assert(parameter && gradient && first_moment && second_moment);

    const std::array parameters{named("layer.weight", parameter->view())};
    const std::array gradients{named("layer.weight", gradient->view())};
    const std::array first_moments{named("layer.weight", first_moment->view())};
    const std::array second_moments{named("layer.weight", second_moment->view())};

    training_checkpoint::TrainingCheckpointView source{
        "42", parameters, gradients, first_moments, second_moments};
    auto image = training_checkpoint::save(source);
    assert(image);

    auto restored = training_checkpoint::load(image->bytes());
    assert(restored);
    assert(restored->step == "42");
    assert(restored->parameters.size() == 1);
    assert(restored->gradients.size() == 1);
    assert(restored->first_moments.size() == 1);
    assert(restored->second_moments.size() == 1);

    assert(restored->parameters[0].name == "layer.weight");
    assert(restored->gradients[0].name == "layer.weight");
    assert(restored->first_moments[0].name == "layer.weight");
    assert(restored->second_moments[0].name == "layer.weight");
    assert(restored->parameters[0].tensor.dtype() == DType::f32);
    assert(restored->gradients[0].tensor.dtype() == DType::f16);
    assert(restored->first_moments[0].tensor.dtype() == DType::f32);
    assert(restored->second_moments[0].tensor.dtype() == DType::u8);
    assert(restored->parameters[0].tensor.shape() == Shape{2});
    assert(restored->gradients[0].tensor.shape() == Shape{2});
    assert(restored->first_moments[0].tensor.shape() == Shape{2});
    assert(restored->second_moments[0].tensor.shape() == Shape{2});
}

} // namespace

int main() {
    training_checkpoint_roundtrip_preserves_groups_names_and_types();
}
