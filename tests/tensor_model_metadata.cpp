// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/model_tensor_metadata.hpp>

#include <cassert>
#include <string>

using namespace cx::tensor;

int main() {
    auto tensor = Tensor::zeros(DType::f32, Shape{2, 3});
    assert(tensor);

    auto metadata = model_tensor_metadata(*tensor, std::nullopt, "layers.0.weight");
    assert(metadata);
    assert(metadata->shape.size() == 2);
    assert(metadata->strides.size() == 2);
    assert(metadata->device == "cpu");
    assert(metadata->parameter == "layers.0.weight");

    auto descriptor = to_model_descriptor(*metadata);
    assert(descriptor);
    auto json = encode_model_tensor_metadata_json(*metadata);
    assert(json);
    auto decoded = decode_model_tensor_metadata_json(*json);
    assert(decoded);
    assert(decoded->shape == metadata->shape);
    assert(decoded->strides == metadata->strides);
    assert(decoded->parameter == metadata->parameter);
    assert(decoded->device == metadata->device);

    auto bad = *metadata;
    bad.strides.pop_back();
    auto rejected = to_model_descriptor(bad);
    assert(!rejected);
    assert(rejected.error() == ModelTensorMetadataError::incompatible_dimensionality);

    auto gguf = model_tensor_metadata(*tensor, "token_embd.weight");
    assert(gguf && gguf->gguf_name == "token_embd.weight");
    auto no_identity = model_tensor_metadata(*tensor);
    assert(!no_identity);
    return 0;
}
