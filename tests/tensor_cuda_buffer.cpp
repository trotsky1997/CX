#include <cx/tensor/cuda_buffer.hpp>

#include <array>
#include <cstddef>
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
    if (!count) {
        std::cerr << count.error().message << '\n';
        return 1;
    }
    if (*count == 0) {
        std::cout << "SKIP: no usable CUDA device\n";
        return 77;
    }

    auto invalid_device = CudaBuffer::allocate(1, *count);
    auto limited = CudaBuffer::allocate(4, 0, 3);
    if (!require(!invalid_device && invalid_device.error().code == ErrorCode::device, "device error") ||
        !require(!limited && limited.error().code == ErrorCode::allocation, "allocation limit")) return 1;

    std::array<std::byte, 4> input{std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}};
    std::array<std::byte, 4> output{};
    auto buffer = CudaBuffer::allocate(8);
    if (!buffer) { std::cerr << buffer.error().message << '\n'; return 1; }
    if (!require(buffer->valid() && buffer->size() == 8 && buffer->device() == 0, "buffer metadata") ||
        !require(buffer->upload(input, 2).has_value(), "upload") ||
        !require(buffer->download(output, 2).has_value() && output == input, "download")) return 1;
    auto range = buffer->upload(input, 5);
    auto range_read = buffer->download(output, 9);
    if (!require(!range && range.error().code == ErrorCode::bounds, "upload bounds") ||
        !require(!range_read && range_read.error().code == ErrorCode::bounds, "download bounds")) return 1;

    CudaBuffer moved(std::move(*buffer));
    if (!require(!buffer->valid() && moved.valid(), "move ownership") ||
        !require(moved.release().has_value() && !moved.valid(), "release") ||
        !require(moved.release().has_value(), "repeat release") ||
        !require(!moved.download(output), "released buffer")) return 1;

    auto empty = CudaBuffer::allocate(0);
    if (!require(empty && empty->valid() && empty->size() == 0, "empty allocation") ||
        !require(empty->upload({}).has_value() && empty->download({}).has_value(), "empty copies")) return 1;

    const std::array<float, 6> values{1, 2, 3, 4, 5, 6};
    auto source = Tensor::from_bytes(DType::f32, Shape{2, 3},
        cx::Bytes{reinterpret_cast<const std::byte*>(values.data()), sizeof(values)});
    if (!source) { std::cerr << source.error().message << '\n'; return 1; }
    const std::array<std::size_t, 2> permutation{1, 0};
    auto transposed = transpose(source->layout(), permutation);
    if (!transposed) { std::cerr << transposed.error().message << '\n'; return 1; }
    const auto original = std::as_const(*source).view();
    auto gpu = CudaTensor::from_view(TensorView{*transposed, original.storage});
    if (!gpu) { std::cerr << gpu.error().message << '\n'; return 1; }
    if (!require(gpu->shape() == Shape{3, 2} && gpu->dtype() == DType::f32 && gpu->device() == 0,
                 "tensor metadata")) return 1;
    CudaTensor tensor(std::move(*gpu));
    if (!require(!gpu->valid() && tensor.valid(), "tensor move")) return 1;
    auto host = tensor.download();
    if (!host) { std::cerr << host.error().message << '\n'; return 1; }
    const std::array<float, 6> expected{1, 4, 2, 5, 3, 6};
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const std::array<std::size_t, 2> index{i / 2, i % 2};
        auto value = read_f32(host->view(), index);
        if (!require(value && *value == expected[i], "strided round trip")) return 1;
    }

    auto zero = Tensor::allocate(DType::f32, Shape{0, 3});
    if (!zero) return 1;
    auto zero_gpu = CudaTensor::from_view(std::as_const(*zero).view());
    if (!zero_gpu) { std::cerr << zero_gpu.error().message << '\n'; return 1; }
    auto zero_host = zero_gpu->download();
    if (!require(zero_host && zero_host->shape() == Shape{0, 3}, "empty tensor round trip")) return 1;
    return 0;
}
