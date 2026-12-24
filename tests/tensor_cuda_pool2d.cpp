#include <cx/tensor/cuda_pool2d.hpp>

#include <cuda_runtime_api.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <vector>

using namespace cx::tensor;

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void check_cuda(cudaError_t status) {
    if (status != cudaSuccess) throw std::runtime_error(cudaGetErrorString(status));
}

Tensor make_tensor(const Shape& shape, const std::vector<float>& values) {
    auto tensor = Tensor::allocate(DType::f32, shape);
    require(bool(tensor), "tensor allocation failed");
    auto count = elements(shape);
    require(bool(count) && *count == values.size(), "incorrect test input size");
    if (!values.empty())
        std::memcpy(tensor->view().storage.data(), values.data(), values.size() * sizeof(float));
    return std::move(*tensor);
}

std::vector<float> read_tensor(TensorView view) {
    auto packed = pack(view);
    require(bool(packed), "tensor packing failed");
    auto count = elements(view.shape());
    require(bool(count), "invalid tensor shape");
    std::vector<float> values(*count);
    if (*count) std::memcpy(values.data(), packed->view().storage.data(), *count * sizeof(float));
    return values;
}

void compare_values(const std::vector<float>& actual, const std::vector<float>& expected) {
    require(actual.size() == expected.size(), "incorrect output size");
    for (std::size_t i = 0; i < actual.size(); ++i) {
        if (std::isnan(expected[i])) require(std::isnan(actual[i]), "expected NaN");
        else if (std::isinf(expected[i])) require(actual[i] == expected[i], "infinity mismatch");
        else require(std::abs(actual[i] - expected[i]) <= 1e-5f * (1.0f + std::abs(expected[i])),
                     "pooling value mismatch");
    }
}

void compare_cpu(TensorView input, const Pool2dOptions& options, CudaPool2dOp op) {
    auto expected = op == CudaPool2dOp::max ? max_pool2d(input, options)
                                             : average_pool2d(input, options);
    auto actual = cuda_pool2d(input, options, op);
    require(bool(expected), "CPU pooling failed");
    require(bool(actual), "CUDA pooling failed");
    require(actual->view().shape() == expected->view().shape(), "output shape mismatch");
    compare_values(read_tensor(actual->view()), read_tensor(expected->view()));
}

struct DeviceTestBuffers {
    float* input = nullptr;
    float* output = nullptr;
    cudaStream_t stream = nullptr;
    ~DeviceTestBuffers() {
        if (stream) cudaStreamSynchronize(stream);
        if (output) cudaFree(output);
        if (input) cudaFree(input);
        if (stream) cudaStreamDestroy(stream);
    }
};

void test_device_stream() {
    DeviceTestBuffers buffers;
    check_cuda(cudaStreamCreateWithFlags(&buffers.stream, cudaStreamNonBlocking));
    check_cuda(cudaMalloc(reinterpret_cast<void**>(&buffers.input), 16 * sizeof(float)));
    check_cuda(cudaMalloc(reinterpret_cast<void**>(&buffers.output), 4 * sizeof(float)));
    const float input[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    float output[4] = {};
    check_cuda(cudaMemcpyAsync(buffers.input, input, sizeof(input), cudaMemcpyHostToDevice, buffers.stream));
    Pool2dOptions options;
    options.kernel_h = options.kernel_w = 2;
    options.stride_h = options.stride_w = 2;
    check_cuda(cuda_pool2d_device(buffers.input, buffers.output, Shape{1, 1, 4, 4},
                                  options, CudaPool2dOp::max, buffers.stream));
    check_cuda(cudaMemcpyAsync(output, buffers.output, sizeof(output), cudaMemcpyDeviceToHost, buffers.stream));
    check_cuda(cudaStreamSynchronize(buffers.stream));
    compare_values(std::vector<float>(output, output + 4), {6, 8, 14, 16});
    require(cuda_pool2d_device(buffers.input, buffers.output, Shape{1, 4, 4}, options,
                               CudaPool2dOp::max, buffers.stream) == cudaErrorInvalidValue,
            "rank-three input must be rejected");
    require(cuda_pool2d_device(nullptr, buffers.output, Shape{1, 1, 4, 4}, options,
                               CudaPool2dOp::max, buffers.stream) == cudaErrorInvalidValue,
            "null input must be rejected");
    require(cuda_pool2d_device(buffers.input, buffers.input, Shape{1, 1, 4, 4}, options,
                               CudaPool2dOp::max, buffers.stream) == cudaErrorInvalidValue,
            "in-place pooling must be rejected");
}

void test_pooling() {
    std::vector<float> values(2 * 3 * 4 * 5);
    for (std::size_t i = 0; i < values.size(); ++i)
        values[i] = float(int(i % 19) - 12) * 0.5f;
    auto input = make_tensor(Shape{2, 3, 4, 5}, values);
    Pool2dOptions options;
    options.kernel_h = 2;
    options.kernel_w = 3;
    options.stride_h = 2;
    options.stride_w = 2;
    options.padding_top = 1;
    options.padding_bottom = 0;
    options.padding_left = 1;
    options.padding_right = 2;
    compare_cpu(input.view(), options, CudaPool2dOp::max);
    compare_cpu(input.view(), options, CudaPool2dOp::average);
    options.count_include_pad = false;
    compare_cpu(input.view(), options, CudaPool2dOp::average);
    options.count_include_pad = true;
    compare_cpu(input.view(), options, CudaPool2dOp::average);

    auto small = make_tensor(Shape{1, 1, 2, 2}, {1, 2, 3, 4});
    Pool2dOptions padded;
    padded.kernel_h = padded.kernel_w = 2;
    padded.padding_top = padded.padding_left = 1;
    auto excluded = cuda_pool2d(small.view(), padded, CudaPool2dOp::average);
    require(bool(excluded), "excluded padding average failed");
    compare_values(read_tensor(excluded->view()), {1, 1.5f, 2, 2, 2.5f, 3, 3, 3.5f, 4});
    padded.count_include_pad = true;
    auto included = cuda_pool2d(small.view(), padded, CudaPool2dOp::average);
    require(bool(included), "included padding average failed");
    compare_values(read_tensor(included->view()), {0.25f, 0.75f, 0.5f, 1, 2.5f, 1.5f, 0.75f, 1.75f, 1});

    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    auto special = make_tensor(Shape{1, 1, 2, 3}, {-inf, -inf, 2, -inf, nan, 4});
    Pool2dOptions window;
    window.kernel_h = window.kernel_w = 2;
    compare_cpu(special.view(), window, CudaPool2dOp::max);
    compare_cpu(special.view(), window, CudaPool2dOp::average);
    auto negative = make_tensor(Shape{1, 1, 1, 2}, {-inf, -inf});
    window.kernel_h = 1;
    auto maximum = cuda_pool2d(negative.view(), window, CudaPool2dOp::max);
    require(bool(maximum), "negative infinity pooling failed");
    compare_values(read_tensor(maximum->view()), {-inf});
}

void test_invalid() {
    auto input = make_tensor(Shape{1, 1, 2, 2}, {1, 2, 3, 4});
    Pool2dOptions options;
    options.stride_h = 0;
    require(!cuda_pool2d(input.view(), options, CudaPool2dOp::max), "zero stride accepted");
    options.stride_h = 1;
    options.kernel_w = 0;
    require(!cuda_pool2d(input.view(), options, CudaPool2dOp::average), "zero kernel accepted");
    options.kernel_w = 1;
    require(!cuda_pool2d(input.view(), options, static_cast<CudaPool2dOp>(99)), "unknown operation accepted");
    auto rank3 = make_tensor(Shape{1, 2, 2}, {1, 2, 3, 4});
    require(!cuda_pool2d(rank3.view(), options, CudaPool2dOp::max), "rank-three input accepted");
    options.padding_top = 2;
    require(!cuda_pool2d(input.view(), options, CudaPool2dOp::average), "empty pooling window accepted");
    options.padding_top = std::numeric_limits<std::size_t>::max();
    require(!cuda_pool2d(input.view(), options, CudaPool2dOp::max), "padding overflow accepted");
}

} // namespace

int main() {
    try {
        test_invalid();
        int devices = 0;
        const auto status = cudaGetDeviceCount(&devices);
        if (status == cudaErrorNoDevice || status == cudaErrorInsufficientDriver ||
            (status == cudaSuccess && devices == 0)) {
            std::puts("CUDA device unavailable; GPU pooling tests skipped");
            return 0;
        }
        check_cuda(status);
        test_device_stream();
        test_pooling();
        std::puts("CUDA pooling tests passed");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "CUDA pooling test failed: %s\n", error.what());
        return 1;
    }
}
