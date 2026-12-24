#if defined(NDEBUG)
#undef NDEBUG
#endif
// SPDX-License-Identifier: Apache-2.0
#include "../examples/lfm2-dapo/src/tensor_checkpoint_bridge.hpp"

#include <array>
#include <cassert>
#include <cstring>
#include <string>
#include <vector>

int main() {
    using namespace dapo::tensor_checkpoint_bridge;
    const std::array<float, 4> weight{1.0f, -2.0f, 3.5f, 4.0f};
    const std::array<float, 2> bias{0.25f, -0.5f};
    const std::array<float, 4> m1{0.1f, 0.2f, 0.3f, 0.4f};
    const std::array<float, 4> m2{1.1f, 1.2f, 1.3f, 1.4f};
    const std::array<std::size_t, 2> matrix_shape{2, 2};
    const std::array<std::size_t, 1> vector_shape{2};
    const std::array<F32TensorView, 2> parameters{{
        {"layer.weight", matrix_shape, weight}, {"layer.bias", vector_shape, bias}}};
    const std::array<F32TensorView, 1> first{{{"layer.weight", matrix_shape, m1}}};
    const std::array<F32TensorView, 1> second{{{"layer.weight", matrix_shape, m2}}};

    const TrainingStateView state{"step-17", parameters, first, second};
    auto image = save(state);
    assert(image);

    auto restored = load(image->bytes());
    assert(restored);
    assert(restored->completed_step == "step-17");
    assert(restored->parameters.size() == 2);
    assert(restored->first_moments.size() == 1);
    assert(restored->second_moments.size() == 1);

    const auto& restored_weight = restored->parameters[0];
    assert(restored_weight.name == "layer.weight");
    assert(restored_weight.tensor.shape() == std::vector<std::size_t>({2, 2}));
    assert(restored_weight.tensor.dtype() == cx::tensor::DType::f32);
    assert(std::memcmp(restored_weight.tensor.view().storage.data(), weight.data(), sizeof(weight)) == 0);

    const auto& restored_bias = restored->parameters[1];
    assert(restored_bias.name == "layer.bias");
    assert(restored_bias.tensor.shape() == std::vector<std::size_t>({2}));
    assert(std::memcmp(restored_bias.tensor.view().storage.data(), bias.data(), sizeof(bias)) == 0);
    assert(restored->first_moments[0].name == "layer.weight");
    assert(std::memcmp(restored->first_moments[0].tensor.view().storage.data(), m1.data(), sizeof(m1)) == 0);
    assert(restored->second_moments[0].name == "layer.weight");
    assert(std::memcmp(restored->second_moments[0].tensor.view().storage.data(), m2.data(), sizeof(m2)) == 0);

    const std::array<F32TensorView, 1> malformed{{{"bad", matrix_shape, bias}}};
    const TrainingStateView bad{"step-18", malformed, {}, {}};
    assert(!save(bad));
    // Snapshot callbacks may reuse download storage after each emitted field.
    std::vector<float> scratch{5.f, 6.f};
    const std::array<std::size_t,1> scratch_shape{2};
    auto snapshot = save_snapshot("23", [&](const SnapshotSink& sink) {
        sink(Collection::parameters, {"p", scratch_shape, scratch});
        scratch.assign({.1f,.2f});
        sink(Collection::first_moments, {"p", scratch_shape, scratch});
        scratch.assign({.3f,.4f});
        sink(Collection::second_moments, {"p", scratch_shape, scratch});
        scratch.assign({99.f,99.f});
    });
    assert(snapshot);
    auto owned = load(snapshot->bytes());
    assert(owned && owned->completed_step == "23");
    float scalar = 0;
    std::memcpy(&scalar, owned->parameters[0].tensor.view().storage.data(), sizeof(scalar));
    assert(scalar == 5.f);
    std::memcpy(&scalar, owned->first_moments[0].tensor.view().storage.data(), sizeof(scalar));
    assert(scalar == .1f);
    std::memcpy(&scalar, owned->second_moments[0].tensor.view().storage.data(), sizeof(scalar));
    assert(scalar == .3f);
    cx::tensor::GgufWriteOptions tiny;
    tiny.max_output_bytes = 1;
    auto limited = save_snapshot("24", [&](const SnapshotSink& sink) {
        sink(Collection::parameters, {"p", scratch_shape, scratch});
    }, tiny);
    assert(!limited && limited.error().code == cx::tensor::checkpoint::Error::Code::limit_exceeded);

}
