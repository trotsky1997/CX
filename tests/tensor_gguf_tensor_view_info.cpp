// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/gguf_tensor_view_info.hpp>

#include <cassert>
#include <cstdint>
#include <string>
#include <vector>

// Source-only fixture. The caller owns the parsed records.
void test_tensor_gguf_tensor_view_info() {
    using namespace cx::tensor;

    GgufTensorViewInfo projected;
    {
        gguf::TensorInfo tensor;
        tensor.name = "blk.0.attn_q.weight";
        tensor.dimensions = {64, 3};
        tensor.type = 2;
        tensor.offset = 128;
        projected = gguf_tensor_view_info(tensor, 108);
        tensor.name.clear();
        tensor.dimensions.clear();
    }
    assert(projected.name == "blk.0.attn_q.weight");
    assert(projected.type == 2);
    assert((projected.shape == std::vector<std::uint64_t>{64, 3}));
    assert(projected.byte_count == 108);
    assert(projected.storage_offset == 128);

    // The supplied encoded size is preserved independently of the offset.
    gguf::TensorInfo other{"output.weight", {4, 2}, 0, 0};
    const auto other_info = gguf_tensor_view_info(other, 32);
    assert(other_info.name == "output.weight");
    assert(other_info.type == 0);
    assert((other_info.shape == std::vector<std::uint64_t>{4, 2}));
    assert(other_info.byte_count == 32);
    assert(other_info.storage_offset == 0);

    // The projected GGUF storage descriptor is independent of the decoded
    // CPU tensor's row-major shape, f32 type, and allocated byte count.
    auto value = Tensor::zeros(DType::f32, {3, 64});
    assert(value && value->view().storage.size() == 3 * 64 * sizeof(float));
    GgufTensorDescriptor descriptor{"decoded.weight", {64, 3}, 2, 256};
    Result<GgufModelParameter> loaded = GgufModelParameter{
        std::move(descriptor), std::move(*value)};
    auto original = gguf_tensor_view_info(loaded, 108);
    assert(original);
    assert(original->name == "decoded.weight" && original->type == 2);
    assert((original->shape == std::vector<std::uint64_t>{64, 3}));
    assert(original->storage_offset == 256 && original->byte_count == 108);
    assert(loaded->value.dtype() == DType::f32);
    assert((loaded->value.shape() == Shape{3, 64}));
    loaded->descriptor.name = "changed";
    loaded->descriptor.dimensions.clear();
    loaded->descriptor.offset = 0;
    assert(original->name == "decoded.weight" && original->storage_offset == 256);
    assert((original->shape == std::vector<std::uint64_t>{64, 3}));

    // A native loader failure must remain a failure with its original code.
    Result<GgufModelParameter> failed = std::unexpected(
        Error{ErrorCode::unsupported, "unsupported GGUF tensor encoding"});
    const auto result = gguf_tensor_view_info(failed, 108);
    assert(!result);
    assert(result.error().code == ErrorCode::unsupported);
    assert(result.error().message == "unsupported GGUF tensor encoding");
}

int main() { test_tensor_gguf_tensor_view_info(); return 0; }
