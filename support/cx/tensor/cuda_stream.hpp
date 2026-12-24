#pragma once

#include "tensor.hpp"

namespace cx::tensor {

// Owning CUDA stream. All operations temporarily select its device and restore
// the caller's current device. Work submitted to a stream is ordered by CUDA;
// this API does not make host-side tensor operations asynchronous or expose
// native handles. Errors are returned as ErrorCode::device unless otherwise
// stated. Destructors attempt release and cannot report errors; call release()
// when the caller needs to observe a destruction failure.
class CudaStream {
    friend struct CudaDeviceAccess;
    friend class CudaEvent;
    void* handle_ = nullptr;
    int device_ = -1;

    CudaStream(void* handle, int device) noexcept : handle_(handle), device_(device) {}
    void reset_noexcept() noexcept;
public:
    CudaStream() noexcept = default;
    ~CudaStream();
    CudaStream(const CudaStream&) = delete;
    CudaStream& operator=(const CudaStream&) = delete;
    CudaStream(CudaStream&&) noexcept;
    CudaStream& operator=(CudaStream&&) noexcept;

    static Result<CudaStream> create(int device = 0);
    int device() const noexcept { return device_; }
    bool valid() const noexcept { return handle_ != nullptr; }

    // Waits for all previously submitted work on this stream. Does not wait
    // for work submitted later. Invalid streams return ErrorCode::device.
    Result<void> synchronize();
    // Destroys the stream. CUDA may defer reclamation until queued work ends.
    // On failure ownership is retained so release can be retried.
    Result<void> release();
};

// Owning CUDA event. record() captures the work already queued on its owning
// stream; subsequent work on that stream is not part of the event. query()
// returns false only for CUDA's explicit not-ready status and true only when
// CUDA reports completion. Event synchronization waits for the recorded work.
// Destructors attempt release and cannot report errors; use release() to
// observe failures. No native CUDA handles or memory addresses are exposed.
class CudaEvent {
    void* handle_ = nullptr;
    int device_ = -1;

    CudaEvent(void* handle, int device) noexcept : handle_(handle), device_(device) {}
    void reset_noexcept() noexcept;
public:
    CudaEvent() noexcept = default;
    ~CudaEvent();
    CudaEvent(const CudaEvent&) = delete;
    CudaEvent& operator=(const CudaEvent&) = delete;
    CudaEvent(CudaEvent&&) noexcept;
    CudaEvent& operator=(CudaEvent&&) noexcept;

    static Result<CudaEvent> create(int device = 0);
    int device() const noexcept { return device_; }
    bool valid() const noexcept { return handle_ != nullptr; }

    // Records the event at the current end of stream's queue. Stream and event
    // must both be valid and owned by the same device.
    Result<void> record(const CudaStream& stream);
    // True means complete; false means still pending. CUDA errors are reported.
    Result<bool> query() const;
    Result<void> synchronize() const;
    // Queues a dependency in stream: later work there waits for this event.
    // Event and stream must be valid and owned by the same device.
    Result<void> wait(const CudaStream& stream) const;
    // Destroys the event. On failure ownership is retained for retry.
    Result<void> release();
};

} // namespace cx::tensor
