// SPDX-License-Identifier: Apache-2.0
// Device results are compared to a separately computed host F64 reference.
#include "cx/tensor/cuda_rmsnorm_backward.hpp"

#include <cmath>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <cstddef>
#include <vector>

namespace cx::tensor::tests {

// Expected derivative for x / sqrt(mean(x*x) + epsilon), including the
// projection term that couples all values in a vector.
std::vector<float> rmsnorm_backward_reference(const std::vector<float>& x,
                                              const std::vector<float>& dy,
                                              float epsilon) {
    const auto width = x.size();
    if (dy.size() != width || width == 0) return {};
    double squares = 0.0;
    for (float value : x) squares += static_cast<double>(value) * value;
    const double inverse = 1.0 / std::sqrt(squares / width + epsilon);
    double projection = 0.0;
    for (std::size_t i = 0; i < width; ++i)
        projection += static_cast<double>(dy[i]) * (static_cast<double>(x[i]) * inverse);
    std::vector<float> result(width);
    for (std::size_t i = 0; i < width; ++i) {
        const double xhat = static_cast<double>(x[i]) * inverse;
        result[i] = static_cast<float>(inverse * (dy[i] - xhat * projection / width));
    }
    return result;
}


} // namespace cx::tensor::tests

namespace {
using namespace cx::tensor;
void need(bool ok, const char* what) {
    if (!ok) { std::fprintf(stderr, "CUDA RMSNorm: %s\n", what); std::abort(); }
}
template<class T> T take(Result<T> value) {
    if (!value) { std::fprintf(stderr, "CUDA RMSNorm: %s\n",value.error().message.c_str()); std::abort(); }
    return std::move(*value);
}
}

int main() {
    using namespace cx::tensor;
    const auto devices = cuda_device_count();
    if (!devices) { std::fprintf(stderr,"%s\n",devices.error().message.c_str()); return 1; }
    if (!*devices) { std::puts("SKIP: no CUDA device"); return 77; }
    const std::array<float,6> x{1,-2,3, 0,0,0}, dy{.5f,1,-1, 1,-.5f,2};
    constexpr float epsilon=.25f;
    auto input = take(Tensor::from_bytes(DType::f32,{2,3},std::as_bytes(std::span{x})));
    auto seed = take(Tensor::from_bytes(DType::f32,{2,3},std::as_bytes(std::span{dy})));
    auto stream = take(CudaStream::create());
    auto event = take(CudaEvent::create());
    CudaTensor result;
    {
        auto dx = take(CudaTensor::from_view(input.view()));
        auto dg = take(CudaTensor::from_view(seed.view()));
        auto short_budget = cuda_rms_norm_backward(dx,dg,epsilon,stream,23);
        need(!short_budget && short_budget.error().code == ErrorCode::allocation, "23 byte budget");
        auto bad = cuda_rms_norm_backward(dx,dg,std::numeric_limits<float>::infinity(),stream);
        need(!bad && bad.error().code == ErrorCode::invalid_data, "non-finite epsilon");
        result = take(cuda_rms_norm_backward(dx,dg,epsilon,stream,24));
        need(event.record(stream).has_value(), "record event after device operation");
        need(event.synchronize().has_value() && take(event.query()), "event complete");
    }
    // Both uploaded device owners are gone before we inspect the result.
    auto host = take(result.download(24));
    need(host.shape()==Shape({2,3}), "owned output shape");
    for(std::size_t row=0; row<2; ++row) {
        std::vector<float> rx(x.begin()+row*3,x.begin()+row*3+3),
                           rg(dy.begin()+row*3,dy.begin()+row*3+3);
        auto ref=tests::rmsnorm_backward_reference(rx,rg,epsilon);
        for(std::size_t j=0;j<3;++j)
            need(std::abs(take(read_f32(host.view(),Shape{row,j}))-ref[j]) < 3e-6f, "row VJP");
    }
    auto empty = take(CudaTensor::allocate(DType::f32,{0,3},0,0));
    auto empty_result = take(cuda_rms_norm_backward(empty,empty,epsilon,stream,0));
    auto empty_host = take(empty_result.download(0));
    need(empty_host.view().storage.empty(), "empty output");
    std::puts("CUDA RMSNorm: rows=2 gradients=6 completed-events=1 owned-bytes=24 empty-bytes=0");
}
