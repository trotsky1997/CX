#include <cx/tensor/cuda_buffer.hpp>
#include <cx/tensor/cuda_stream.hpp>

#include <iostream>
#include <utility>

using namespace cx::tensor;

namespace {
bool require(bool condition, const char* message) {
    if (!condition) std::cerr << message << '\n';
    return condition;
}
}

int main() {
    auto count = cuda_device_count();
    if (!count) { std::cerr << count.error().message << '\n'; return 1; }
    if (*count == 0) { std::cout << "SKIP: no usable CUDA device\n"; return 77; }

    auto bad_stream = CudaStream::create(*count);
    auto bad_event = CudaEvent::create(*count);
    auto stream_result = CudaStream::create(0);
    auto event_result = CudaEvent::create(0);
    if (!require(!bad_stream && bad_stream.error().code == ErrorCode::device, "invalid stream device") ||
        !require(!bad_event && bad_event.error().code == ErrorCode::device, "invalid event device") ||
        !stream_result || !event_result) return 1;
    auto stream = std::move(*stream_result);
    auto event = std::move(*event_result);
    CudaStream invalid_stream;
    CudaEvent invalid_event;
    if (!require(!event.record(invalid_stream), "record rejects invalid stream") ||
        !require(!event.wait(invalid_stream), "wait rejects invalid stream") ||
        !require(!invalid_event.record(stream), "record rejects invalid event") ||
        !require(!invalid_event.wait(stream), "wait rejects invalid event")) return 1;

    if (*count > 1) {
        auto other_stream = CudaStream::create(1);
        auto other_event = CudaEvent::create(1);
        if (!other_stream || !other_event ||
            !require(!event.record(*other_stream), "record rejects mismatched device") ||
            !require(!event.wait(*other_stream), "wait rejects mismatched device") ||
            !require(!other_event->wait(stream), "wait rejects mismatched event device")) return 1;
    }

    if (!require(event.record(stream).has_value(), "record event") ||
        !require(event.synchronize().has_value(), "synchronize event")) return 1;
    auto ready = event.query();
    if (!require(ready && *ready, "recorded event reports complete") ||
        !require(event.wait(stream).has_value(), "stream waits for event") ||
        !require(stream.synchronize().has_value(), "synchronize stream")) return 1;

    CudaStream moved_stream(std::move(stream));
    CudaEvent moved_event(std::move(event));
    if (!require(!stream.valid() && moved_stream.valid(), "move stream ownership") ||
        !require(!event.valid() && moved_event.valid(), "move event ownership") ||
        !require(moved_event.release().has_value() && !moved_event.valid(), "release event") ||
        !require(moved_stream.release().has_value() && !moved_stream.valid(), "release stream") ||
        !require(moved_event.release().has_value() && moved_stream.release().has_value(), "repeat release")) return 1;
    return 0;
}
