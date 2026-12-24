#include "cuda_pool2d.hpp"

#include <limits>
#include <string>

// Internal launch entry point. Shape and options have been validated by the
// C++ wrapper before reaching the CUDA translation unit.
cudaError_t cx_cuda_pool2d_launch(const float* input, float* output,
                                 std::size_t n, std::size_t c,
                                 std::size_t h, std::size_t w,
                                 std::size_t oh, std::size_t ow,
                                 std::size_t kernel_h, std::size_t kernel_w,
                                 std::size_t stride_h, std::size_t stride_w,
                                 std::size_t padding_top, std::size_t padding_left,
                                 bool include_pad, bool average,
                                 cudaStream_t stream);

namespace cx::tensor {
namespace {

bool valid_operation(CudaPool2dOp operation) {
    return operation == CudaPool2dOp::max || operation == CudaPool2dOp::average;
}

bool padded_extent_fits(std::size_t extent, std::size_t before, std::size_t after) {
    constexpr auto limit = std::numeric_limits<std::size_t>::max();
    return before <= limit - extent && after <= limit - extent - before;
}

bool geometry_fits(const Shape& shape, const Pool2dOptions& options) {
    return shape.size() == 4 && options.kernel_h && options.kernel_w &&
           options.stride_h && options.stride_w &&
           padded_extent_fits(shape[2], options.padding_top, options.padding_bottom) &&
           padded_extent_fits(shape[3], options.padding_left, options.padding_right);
}

Result<Tensor> device_error(cudaError_t status, const char* operation) {
    return std::unexpected(Error{ErrorCode::device,
        std::string(operation) + ": " + cudaGetErrorString(status)});
}

struct DeviceBuffers {
    void* input = nullptr;
    void* output = nullptr;
    ~DeviceBuffers() {
        if (output) cudaFree(output);
        if (input) cudaFree(input);
    }
};

} // namespace

cudaError_t cuda_pool2d_device(const float* input, float* output,
                              const Shape& input_shape,
                              const Pool2dOptions& options,
                              CudaPool2dOp operation, cudaStream_t stream) {
    if (!valid_operation(operation) || !geometry_fits(input_shape, options))
        return cudaErrorInvalidValue;
    auto output_shape = pool2d_shape(input_shape, options);
    if (!output_shape || output_shape->size() != 4) return cudaErrorInvalidValue;
    auto input_count = elements(input_shape);
    auto output_count = elements(*output_shape);
    constexpr auto max_floats = std::numeric_limits<std::size_t>::max() / sizeof(float);
    if (!input_count || !output_count || *input_count > max_floats || *output_count > max_floats)
        return cudaErrorInvalidValue;
    if (!*output_count) return cudaSuccess;
    if (!input || !output || input == output) return cudaErrorInvalidValue;
    return cx_cuda_pool2d_launch(input, output, input_shape[0], input_shape[1],
                                input_shape[2], input_shape[3], (*output_shape)[2],
                                (*output_shape)[3], options.kernel_h, options.kernel_w,
                                options.stride_h, options.stride_w, options.padding_top, options.padding_left,
                                options.count_include_pad.value_or(false),operation==CudaPool2dOp::average,stream);
}

Result<Tensor> cuda_pool2d(TensorView input, const Pool2dOptions& options,
                          CudaPool2dOp operation) {
    if (input.dtype() != DType::f32)
        return std::unexpected(Error{ErrorCode::dtype, "CUDA pooling expects F32"});
    if (!valid_operation(operation))
        return std::unexpected(Error{ErrorCode::unsupported, "unknown CUDA pooling operation"});
    if (!geometry_fits(input.shape(), options))
        return std::unexpected(Error{ErrorCode::incompatible_shape, "invalid CUDA pooling geometry"});
    auto shape = pool2d_shape(input.shape(), options);
    if (!shape) return std::unexpected(shape.error());
    auto input_count = elements(input.shape());
    if (!input_count) return std::unexpected(input_count.error());
    auto output_count = elements(*shape);
    if (!output_count) return std::unexpected(output_count.error());
    constexpr auto max_floats = std::numeric_limits<std::size_t>::max() / sizeof(float);
    if (*input_count > max_floats || *output_count > max_floats)
        return std::unexpected(Error{ErrorCode::incompatible_shape, "CUDA pooling buffer size overflow"});
    auto output = Tensor::allocate(DType::f32, *shape);
    if (!output || !*output_count) return output;
    auto packed = pack(input);
    if (!packed) return std::unexpected(packed.error());

    DeviceBuffers buffers;
    auto status = cudaMalloc(&buffers.input, *input_count * sizeof(float));
    if (status != cudaSuccess) return device_error(status, "cudaMalloc(input)");
    status = cudaMalloc(&buffers.output, *output_count * sizeof(float));
    if (status != cudaSuccess) return device_error(status, "cudaMalloc(output)");
    status = cudaMemcpy(buffers.input, packed->view().storage.data(),
                        *input_count * sizeof(float), cudaMemcpyHostToDevice);
    if (status != cudaSuccess) return device_error(status, "cudaMemcpy(input)");
    status = cuda_pool2d_device(static_cast<const float*>(buffers.input),
                                static_cast<float*>(buffers.output), input.shape(),
                                options, operation, nullptr);
    if (status != cudaSuccess) return device_error(status, "CUDA pooling launch");
    status = cudaStreamSynchronize(nullptr);
    if (status != cudaSuccess) return device_error(status, "CUDA pooling execution");
    status = cudaMemcpy(output->view().storage.data(), buffers.output,
                        *output_count * sizeof(float), cudaMemcpyDeviceToHost);
    if (status != cudaSuccess) return device_error(status, "cudaMemcpy(output)");
    return output;
}

} // namespace cx::tensor
