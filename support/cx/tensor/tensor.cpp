#include "tensor.hpp"

#include <cstring>
#include <new>
#include <stdexcept>

namespace cx::tensor {
namespace {
Error allocation_error() { return {ErrorCode::allocation, "tensor allocation failed"}; }

} // namespace

Result<Tensor> Tensor::allocate_layout(Layout layout,std::size_t bytes) {
    try { return Tensor(std::move(layout),cx::Buffer::with_size(bytes)); }
    catch(const std::bad_alloc&) { return std::unexpected(allocation_error()); }
    catch(const std::length_error&) { return std::unexpected(allocation_error()); }
}

Result<Tensor> Tensor::allocate(DType dtype, Shape shape, std::size_t max_bytes) {
    try {
        auto layout = contiguous_layout(dtype, std::move(shape));
        if (!layout) return std::unexpected(layout.error());
        auto bytes = required_bytes(*layout);
        if (!bytes) return std::unexpected(bytes.error());
        if (*bytes > max_bytes)
            return std::unexpected(Error{ErrorCode::allocation, "tensor exceeds byte limit"});
        return allocate_layout(std::move(*layout), *bytes);
    } catch (const std::bad_alloc&) {
        return std::unexpected(allocation_error());
    } catch (const std::length_error&) {
        return std::unexpected(allocation_error());
    }
}

Result<Tensor> Tensor::from_bytes(DType dtype, Shape shape, cx::Bytes input,
                                  std::size_t max_bytes) {
    try {
        auto layout = contiguous_layout(dtype, std::move(shape));
        if (!layout) return std::unexpected(layout.error());
        auto bytes = required_bytes(*layout);
        if (!bytes) return std::unexpected(bytes.error());
        if (*bytes > max_bytes)
            return std::unexpected(Error{ErrorCode::allocation, "tensor exceeds byte limit"});
        if (input.size() != *bytes)
            return std::unexpected(Error{ErrorCode::invalid_data, "input byte count does not match shape"});
        auto result = allocate_layout(std::move(*layout), *bytes);
        if (!result) return std::unexpected(result.error());
        if (!input.empty()) std::memcpy(result->view().storage.data(), input.data(), input.size());
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected(allocation_error());
    } catch (const std::length_error&) {
        return std::unexpected(allocation_error());
    }
}

Result<Tensor> Tensor::clone() const {
    try { return pack(view(),storage_.size()); }
    catch(const std::bad_alloc&) { return std::unexpected(allocation_error()); }
    catch(const std::length_error&) { return std::unexpected(allocation_error()); }
}

Result<Tensor> pack(TensorView source, std::size_t max_bytes) {
    try {
        auto output_layout = contiguous_layout(source.layout.dtype, source.layout.shape);
        if (!output_layout) return std::unexpected(output_layout.error());
        auto bytes = required_bytes(*output_layout);
        if (!bytes) return std::unexpected(bytes.error());
        if (*bytes > max_bytes)
            return std::unexpected(Error{ErrorCode::allocation, "tensor exceeds byte limit"});
        auto result = Tensor::allocate(source.layout.dtype,source.layout.shape,max_bytes);
        if (!result) return std::unexpected(result.error());
        auto source_bytes = required_bytes(source.layout);
        if (!source_bytes) return std::unexpected(source_bytes.error());
        if (*source_bytes > source.storage.size()) return std::unexpected(Error{ErrorCode::bounds,"tensor view exceeds storage"});
        auto count = elements(source.layout.shape);
        if (!count) return std::unexpected(count.error());
        const auto width = element_size(source.layout.dtype);
        for (std::size_t linear = 0; linear < *count; ++linear) {
            const auto index = index_from_linear(source.layout.shape, linear);
            auto source_offset = locate(source.layout, index, source.storage.size());
            if (!source_offset) return std::unexpected(source_offset.error());
            std::memcpy(result->view().storage.data() + linear * width,
                        source.storage.data() + *source_offset, width);
        }
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected(allocation_error());
    } catch (const std::length_error&) {
        return std::unexpected(allocation_error());
    }
}

Result<float> read_f32(TensorView source, std::span<const std::size_t> index) {
    if (source.layout.dtype != DType::f32)
        return std::unexpected(Error{ErrorCode::dtype, "read_f32 requires f32 tensor"});
    auto offset = locate(source.layout, index, source.storage.size());
    if (!offset) return std::unexpected(offset.error());
    float value;
    std::memcpy(&value, source.storage.data() + *offset, sizeof(value));
    return value;
}

Result<void> write_f32(MutableTensorView destination,
                       std::span<const std::size_t> index, float value) {
    if (destination.layout.dtype != DType::f32)
        return std::unexpected(Error{ErrorCode::dtype, "write_f32 requires f32 tensor"});
    auto offset = locate(destination.layout, index, destination.storage.size());
    if (!offset) return std::unexpected(offset.error());
    std::memcpy(destination.storage.data() + *offset, &value, sizeof(value));
    return {};
}
} // namespace cx::tensor
