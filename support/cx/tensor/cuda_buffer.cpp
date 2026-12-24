#include "cuda_buffer.hpp"
#include <cuda_runtime_api.h>

#include <string>
#include <utility>

namespace cx::tensor {
namespace {
Error device_error(const char* operation, cudaError_t status) {
    return {ErrorCode::device, std::string(operation) + ": " + cudaGetErrorString(status)};
}

// CUDA's current device is local to the calling host thread.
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

Result<void> finish_copy(DeviceGuard& guard, cudaError_t status) {
    auto restored = guard.restore();
    if (!restored) return restored;
    if (status != cudaSuccess) return std::unexpected(device_error("cudaMemcpy", status));
    return {};
}

Result<void> check_range(bool valid, std::size_t size, std::size_t offset, std::size_t count) {
    if (!valid) return std::unexpected(Error{ErrorCode::device, "CUDA buffer is not valid"});
    if (offset > size || count > size - offset)
        return std::unexpected(Error{ErrorCode::bounds, "CUDA buffer range out of bounds"});
    return {};
}
} // namespace

Result<int> cuda_device_count() {
    int count = 0;
    const auto status = cudaGetDeviceCount(&count);
    if (status == cudaErrorNoDevice || status == cudaErrorInsufficientDriver) return 0;
    if (status != cudaSuccess) return std::unexpected(device_error("cudaGetDeviceCount", status));
    return count;
}

CudaBuffer::~CudaBuffer() { reset_noexcept(); }

CudaBuffer::CudaBuffer(CudaBuffer&& other) noexcept
    : ptr_(std::exchange(other.ptr_, nullptr)), size_(std::exchange(other.size_, 0)),
      device_(std::exchange(other.device_, -1)) {}

CudaBuffer& CudaBuffer::operator=(CudaBuffer&& other) noexcept {
    if (this != &other) {
        reset_noexcept();
        ptr_ = std::exchange(other.ptr_, nullptr);
        size_ = std::exchange(other.size_, 0);
        device_ = std::exchange(other.device_, -1);
    }
    return *this;
}

void CudaBuffer::reset_noexcept() noexcept {
    if (ptr_) {
        int previous = -1;
        if (cudaGetDevice(&previous) == cudaSuccess) {
            if (previous == device_ || cudaSetDevice(device_) == cudaSuccess) {
                (void)cudaFree(ptr_);
                if (previous != device_) (void)cudaSetDevice(previous);
            }
        }
    }
    ptr_ = nullptr;
    size_ = 0;
    device_ = -1;
}

Result<CudaBuffer> CudaBuffer::allocate(std::size_t bytes, int device, std::size_t max_bytes) {
    if (bytes > max_bytes)
        return std::unexpected(Error{ErrorCode::allocation, "CUDA allocation exceeds byte limit"});
    auto count = cuda_device_count();
    if (!count) return std::unexpected(count.error());
    if (device < 0 || device >= *count)
        return std::unexpected(Error{ErrorCode::device, "CUDA device unavailable or index out of range"});
    DeviceGuard guard;
    auto entered = guard.enter(device);
    if (!entered) return std::unexpected(entered.error());
    void* ptr = nullptr;
    const auto status = bytes ? cudaMalloc(&ptr, bytes) : cudaSuccess;
    CudaBuffer buffer(ptr, bytes, device);
    auto restored = guard.restore();
    if (!restored) return std::unexpected(restored.error());
    if (status != cudaSuccess) return std::unexpected(device_error("cudaMalloc", status));
    return buffer;
}

Result<void> CudaBuffer::upload(cx::Bytes host, std::size_t offset) {
    auto range = check_range(valid(), size_, offset, host.size());
    if (!range) return range;
    DeviceGuard guard;
    auto entered = guard.enter(device_);
    if (!entered) return entered;
    const auto status = host.empty() ? cudaSuccess :
        cudaMemcpy(static_cast<std::byte*>(ptr_) + offset, host.data(), host.size(), cudaMemcpyHostToDevice);
    return finish_copy(guard, status);
}

Result<void> CudaBuffer::download(cx::MutableBytes host, std::size_t offset) const {
    auto range = check_range(valid(), size_, offset, host.size());
    if (!range) return range;
    DeviceGuard guard;
    auto entered = guard.enter(device_);
    if (!entered) return entered;
    const auto status = host.empty() ? cudaSuccess :
        cudaMemcpy(host.data(), static_cast<const std::byte*>(ptr_) + offset, host.size(), cudaMemcpyDeviceToHost);
    return finish_copy(guard, status);
}

Result<void> CudaBuffer::release() {
    if (!valid()) return {};
    DeviceGuard guard;
    auto entered = guard.enter(device_);
    if (!entered) return entered;
    const auto status = ptr_ ? cudaFree(ptr_) : cudaSuccess;
    if (status == cudaSuccess) {
        ptr_ = nullptr;
        size_ = 0;
        device_ = -1;
    }
    auto restored = guard.restore();
    if (!restored) return restored;
    if (status != cudaSuccess) return std::unexpected(device_error("cudaFree", status));
    return {};
}

Result<CudaTensor> CudaTensor::allocate(DType dtype, Shape shape, int device,std::size_t max_bytes){
    auto layout=contiguous_layout(dtype,std::move(shape));
    if(!layout)return std::unexpected(layout.error());
    auto bytes=required_bytes(*layout);
    if(!bytes)return std::unexpected(bytes.error());
    auto storage=CudaBuffer::allocate(*bytes,device,max_bytes);
    if(!storage)return std::unexpected(storage.error());
    return CudaTensor(std::move(*layout),std::move(*storage));
}
Result<CudaTensor> CudaTensor::from_view(TensorView view, int device, std::size_t max_bytes) {
    auto packed = pack(std::move(view), max_bytes);
    if (!packed) return std::unexpected(packed.error());
    const auto host = std::as_const(*packed).view();
    auto buffer = CudaBuffer::allocate(host.storage.size(), device, max_bytes);
    if (!buffer) return std::unexpected(buffer.error());
    auto uploaded = buffer->upload(host.storage);
    if (!uploaded) return std::unexpected(uploaded.error());
    return CudaTensor(host.layout, std::move(*buffer));
}

Result<Tensor> CudaTensor::download(std::size_t max_bytes) const {
    if (!valid()) return std::unexpected(Error{ErrorCode::device, "CUDA tensor is not valid"});
    auto host = Tensor::allocate(dtype(), shape(), max_bytes);
    if (!host) return std::unexpected(host.error());
    auto copied = storage_.download(host->view().storage);
    if (!copied) return std::unexpected(copied.error());
    return host;
}

} // namespace cx::tensor
