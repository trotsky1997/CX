// SPDX-License-Identifier: Apache-2.0
#include "cuda_stream.hpp"

#include <cuda_runtime_api.h>

#include <string>
#include <utility>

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

Result<void> finish(DeviceGuard& guard, cudaError_t status, const char* operation) {
    auto restored = guard.restore();
    if (!restored) return restored;
    if (status != cudaSuccess) return std::unexpected(device_error(operation, status));
    return {};
}
} // namespace

CudaStream::~CudaStream() { reset_noexcept(); }
CudaStream::CudaStream(CudaStream&& other) noexcept
    : handle_(std::exchange(other.handle_, nullptr)), device_(std::exchange(other.device_, -1)) {}
CudaStream& CudaStream::operator=(CudaStream&& other) noexcept {
    if (this != &other) {
        reset_noexcept();
        handle_ = std::exchange(other.handle_, nullptr);
        device_ = std::exchange(other.device_, -1);
    }
    return *this;
}
void CudaStream::reset_noexcept() noexcept { (void)release(); }

Result<CudaStream> CudaStream::create(int device) {
    int count = 0;
    auto status = cudaGetDeviceCount(&count);
    if (status != cudaSuccess) return std::unexpected(device_error("cudaGetDeviceCount", status));
    if (device < 0 || device >= count)
        return std::unexpected(Error{ErrorCode::device, "CUDA device unavailable or index out of range"});
    DeviceGuard guard;
    auto entered = guard.enter(device);
    if (!entered) return std::unexpected(entered.error());
    cudaStream_t stream = nullptr;
    status = cudaStreamCreateWithFlags(&stream, cudaStreamNonBlocking);
    CudaStream result(reinterpret_cast<void*>(stream), device);
    auto restored = guard.restore();
    if (!restored) return std::unexpected(restored.error());
    if (status != cudaSuccess) return std::unexpected(device_error("cudaStreamCreateWithFlags", status));
    return result;
}
Result<void> CudaStream::synchronize() {
    if (!valid()) return std::unexpected(Error{ErrorCode::device, "CUDA stream is not valid"});
    DeviceGuard guard;
    auto entered = guard.enter(device_);
    if (!entered) return entered;
    const auto status = cudaStreamSynchronize(reinterpret_cast<cudaStream_t>(handle_));
    return finish(guard, status, "cudaStreamSynchronize");
}
Result<void> CudaStream::release() {
    if (!valid()) return {};
    DeviceGuard guard;
    auto entered = guard.enter(device_);
    if (!entered) return entered;
    const auto status = cudaStreamDestroy(reinterpret_cast<cudaStream_t>(handle_));
    if (status == cudaSuccess) { handle_ = nullptr; device_ = -1; }
    return finish(guard, status, "cudaStreamDestroy");
}

CudaEvent::~CudaEvent() { reset_noexcept(); }
CudaEvent::CudaEvent(CudaEvent&& other) noexcept
    : handle_(std::exchange(other.handle_, nullptr)), device_(std::exchange(other.device_, -1)) {}
CudaEvent& CudaEvent::operator=(CudaEvent&& other) noexcept {
    if (this != &other) {
        reset_noexcept();
        handle_ = std::exchange(other.handle_, nullptr);
        device_ = std::exchange(other.device_, -1);
    }
    return *this;
}
void CudaEvent::reset_noexcept() noexcept { (void)release(); }

Result<CudaEvent> CudaEvent::create(int device) {
    int count = 0;
    auto status = cudaGetDeviceCount(&count);
    if (status != cudaSuccess) return std::unexpected(device_error("cudaGetDeviceCount", status));
    if (device < 0 || device >= count)
        return std::unexpected(Error{ErrorCode::device, "CUDA device unavailable or index out of range"});
    DeviceGuard guard;
    auto entered = guard.enter(device);
    if (!entered) return std::unexpected(entered.error());
    cudaEvent_t event = nullptr;
    status = cudaEventCreateWithFlags(&event, cudaEventDisableTiming);
    CudaEvent result(reinterpret_cast<void*>(event), device);
    auto restored = guard.restore();
    if (!restored) return std::unexpected(restored.error());
    if (status != cudaSuccess) return std::unexpected(device_error("cudaEventCreateWithFlags", status));
    return result;
}
Result<void> CudaEvent::record(const CudaStream& stream) {
    if (!valid()) return std::unexpected(Error{ErrorCode::device, "CUDA event is not valid"});
    if (!stream.valid()) return std::unexpected(Error{ErrorCode::device, "CUDA stream is not valid"});
    if (device_ != stream.device())
        return std::unexpected(Error{ErrorCode::device, "CUDA event and stream belong to different devices"});
    DeviceGuard guard;
    auto entered = guard.enter(device_);
    if (!entered) return entered;
    const auto status = cudaEventRecord(reinterpret_cast<cudaEvent_t>(handle_),
                                        reinterpret_cast<cudaStream_t>(stream.handle_));
    return finish(guard, status, "cudaEventRecord");
}
Result<bool> CudaEvent::query() const {
    if (!valid()) return std::unexpected(Error{ErrorCode::device, "CUDA event is not valid"});
    DeviceGuard guard;
    auto entered = guard.enter(device_);
    if (!entered) return std::unexpected(entered.error());
    const auto status = cudaEventQuery(reinterpret_cast<cudaEvent_t>(handle_));
    auto restored = guard.restore();
    if (!restored) return std::unexpected(restored.error());
    if (status == cudaSuccess) return true;
    if (status == cudaErrorNotReady) return false;
    return std::unexpected(device_error("cudaEventQuery", status));
}
Result<void> CudaEvent::synchronize() const {
    if (!valid()) return std::unexpected(Error{ErrorCode::device, "CUDA event is not valid"});
    DeviceGuard guard;
    auto entered = guard.enter(device_);
    if (!entered) return entered;
    const auto status = cudaEventSynchronize(reinterpret_cast<cudaEvent_t>(handle_));
    return finish(guard, status, "cudaEventSynchronize");
}
Result<void> CudaEvent::wait(const CudaStream& stream) const {
    if (!valid()) return std::unexpected(Error{ErrorCode::device, "CUDA event is not valid"});
    if (!stream.valid()) return std::unexpected(Error{ErrorCode::device, "CUDA stream is not valid"});
    if (device_ != stream.device())
        return std::unexpected(Error{ErrorCode::device, "CUDA event and stream belong to different devices"});
    DeviceGuard guard;
    auto entered = guard.enter(device_);
    if (!entered) return entered;
    const auto status = cudaStreamWaitEvent(reinterpret_cast<cudaStream_t>(stream.handle_),
                                            reinterpret_cast<cudaEvent_t>(handle_), 0);
    return finish(guard, status, "cudaStreamWaitEvent");
}
Result<void> CudaEvent::release() {
    if (!valid()) return {};
    DeviceGuard guard;
    auto entered = guard.enter(device_);
    if (!entered) return entered;
    const auto status = cudaEventDestroy(reinterpret_cast<cudaEvent_t>(handle_));
    if (status == cudaSuccess) { handle_ = nullptr; device_ = -1; }
    return finish(guard, status, "cudaEventDestroy");
}

} // namespace cx::tensor
