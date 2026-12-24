#pragma once

#include <cx/tensor/cuda_buffer.hpp>
#include <cx/tensor/tensor.hpp>

#include <cstddef>
#include <cstdint>
#include <span>

namespace cx::tensor {

// Owns a contiguous F32 embedding table on a CUDA device. The table must have
// rank two and shape [rows, width].
class CudaEmbedding {
    Shape shape_;
    CudaBuffer storage_;

    CudaEmbedding(Shape shape, CudaBuffer storage)
        : shape_(std::move(shape)), storage_(std::move(storage)) {}

public:
    CudaEmbedding() = default;
    CudaEmbedding(const CudaEmbedding&) = delete;
    CudaEmbedding& operator=(const CudaEmbedding&) = delete;
    CudaEmbedding(CudaEmbedding&&) noexcept = default;
    CudaEmbedding& operator=(CudaEmbedding&&) noexcept = default;

    // Packs and transfers a rank-two F32 view to the selected device.
    static Result<CudaEmbedding> from_view(
        TensorView table, int device = 0, std::size_t max_bytes = default_max_bytes);

    bool valid() const noexcept { return storage_.valid(); }
    const Shape& shape() const noexcept { return shape_; }
    std::size_t rows() const noexcept { return shape_.empty() ? 0 : shape_[0]; }
    std::size_t width() const noexcept { return shape_.size() < 2 ? 0 : shape_[1]; }
    int device() const noexcept { return storage_.device(); }

    // Transfers caller-owned row indices to the embedding's device, launches
    // the gather kernel there, then returns a contiguous CPU tensor of shape
    // [indices.size(), width]. Every index must be in [0, rows()).
    Result<Tensor> gather_rows(
        std::span<const std::int64_t> indices,
        std::size_t max_bytes = default_max_bytes) const;
};

} // namespace cx::tensor
