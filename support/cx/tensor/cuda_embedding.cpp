#include "cuda_embedding.hpp"

#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <cuda_runtime_api.h>

namespace cx::tensor {
namespace {

Error device_error(const char* operation, cudaError_t status) {
    return {ErrorCode::device, std::string(operation) + ": " + cudaGetErrorString(status)};
}

class DeviceGuard {
    int previous_ = -1;
    bool changed_ = false;
public:
    DeviceGuard() = default;
    DeviceGuard(const DeviceGuard&) = delete;
    DeviceGuard& operator=(const DeviceGuard&) = delete;
    ~DeviceGuard() { if (changed_) (void)cudaSetDevice(previous_); }

    Result<void> enter(int device) {
        if (device < 0)
            return std::unexpected(Error{ErrorCode::device, "negative CUDA device index"});
        auto status = cudaGetDevice(&previous_);
        if (status != cudaSuccess) return std::unexpected(device_error("cudaGetDevice", status));
        if (previous_ != device) {
            status = cudaSetDevice(device);
            if (status != cudaSuccess) return std::unexpected(device_error("cudaSetDevice", status));
            changed_ = true;
        }
        return {};
    }
    Result<void> restore() {
        if (!changed_) return {};
        const auto status = cudaSetDevice(previous_);
        if (status != cudaSuccess) return std::unexpected(device_error("restore CUDA device", status));
        changed_ = false;
        return {};
    }
};

extern "C" cudaError_t cx_cuda_embedding_gather(
    const float* table, const std::int64_t* indices, float* output,
    std::size_t index_count, std::size_t width, cudaStream_t stream);

} // namespace

Result<CudaEmbedding> CudaEmbedding::from_view(TensorView table, int device,
                                                std::size_t max_bytes) {
    if (table.layout.dtype != DType::f32 || table.layout.shape.size() != 2)
        return std::unexpected(Error{ErrorCode::invalid_shape, "CUDA embedding table must be rank-two F32"});
    const auto rows = table.layout.shape[0];
    const auto width = table.layout.shape[1];
    if (width != 0 && rows > std::numeric_limits<std::size_t>::max() / width)
        return std::unexpected(Error{ErrorCode::allocation, "CUDA embedding table size overflows"});
    auto packed = pack(std::move(table), max_bytes);
    if (!packed) return std::unexpected(packed.error());
    const auto view = std::as_const(*packed).view();
    auto storage = CudaBuffer::allocate(view.storage.size(), device, max_bytes);
    if (!storage) return std::unexpected(storage.error());
    auto uploaded = storage->upload(view.storage);
    if (!uploaded) return std::unexpected(uploaded.error());
    return CudaEmbedding(view.layout.shape, std::move(*storage));
}

Result<Tensor> CudaEmbedding::gather_rows(std::span<const std::int64_t> indices,
                                           std::size_t max_bytes) const {
    if (!valid())
        return std::unexpected(Error{ErrorCode::device, "CUDA embedding table is not valid"});
    for (const auto index : indices) {
        if (index < 0 || static_cast<std::uint64_t>(index) >= rows())
            return std::unexpected(Error{ErrorCode::bounds, "CUDA embedding row index out of bounds"});
    }
    const auto row_count = rows();
    const auto row_width = width();
    if (row_width != 0 && indices.size() > std::numeric_limits<std::size_t>::max() / row_width)
        return std::unexpected(Error{ErrorCode::allocation, "CUDA embedding output size overflows"});
    Shape output_shape{indices.size(), row_width};
    auto output = Tensor::allocate(DType::f32, output_shape, max_bytes);
    if (!output) return std::unexpected(output.error());
    if (indices.empty() || row_width == 0) return output;

    if (indices.size() > std::numeric_limits<std::size_t>::max() / sizeof(std::int64_t))
        return std::unexpected(Error{ErrorCode::allocation, "CUDA embedding index size overflows"});
    const auto index_bytes = indices.size() * sizeof(std::int64_t);
    auto device_indices = CudaBuffer::allocate(index_bytes, device(), max_bytes);
    if (!device_indices) return std::unexpected(device_indices.error());
    auto uploaded = device_indices->upload(cx::Bytes(
        reinterpret_cast<const std::byte*>(indices.data()), index_bytes));
    if (!uploaded) return std::unexpected(uploaded.error());

    auto device_output = CudaBuffer::allocate(output->view().storage.size(),device(),max_bytes);
    if (!device_output) return std::unexpected(device_output.error());
    DeviceGuard guard;
    auto entered = guard.enter(device());
    if (!entered) return std::unexpected(entered.error());
    const auto* table_ptr = static_cast<const float*>(storage_.data());
    const auto* index_ptr = static_cast<const std::int64_t*>(device_indices->data());
    auto* output_ptr = static_cast<float*>(device_output->data());
    auto status = cx_cuda_embedding_gather(table_ptr, index_ptr, output_ptr,
                                           indices.size(), row_width, nullptr);
    if (status == cudaSuccess) status = cudaDeviceSynchronize();
    auto restored = guard.restore();
    if (!restored) return std::unexpected(restored.error());
    if (status != cudaSuccess) return std::unexpected(device_error("CUDA embedding gather", status));
    auto downloaded=device_output->download(output->view().storage);
    if(!downloaded)return std::unexpected(downloaded.error());
    return output;
}

} // namespace cx::tensor
