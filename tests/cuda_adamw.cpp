// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/cuda_adamw.hpp>

#include <cuda_runtime_api.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <utility>
#include <vector>

namespace {
using namespace cx::tensor;

void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "CUDA AdamW test failed: %s\n", message);
        std::abort();
    }
}
void cuda_ok(cudaError_t status) {
    if (status != cudaSuccess) {
        std::fprintf(stderr, "CUDA test setup failed: %s\n", cudaGetErrorString(status));
        std::abort();
    }
}
CudaBuffer upload(const std::vector<float>& values) {
    auto result = CudaBuffer::allocate(values.size() * sizeof(float), 0);
    require(bool(result), "allocate input");
    auto buffer = std::move(result.value());
    if (!values.empty())
        cuda_ok(cudaMemcpy(buffer.data(), values.data(), values.size() * sizeof(float), cudaMemcpyHostToDevice));
    return buffer;
}
std::vector<float> read(const CudaBuffer& buffer) {
    std::vector<float> values(buffer.size() / sizeof(float));
    if (!values.empty())
        cuda_ok(cudaMemcpy(values.data(), buffer.data(), buffer.size(), cudaMemcpyDeviceToHost));
    return values;
}
void near(float actual, double expected) {
    require(std::abs(double(actual) - expected) <= 2e-5 * (1.0 + std::abs(expected)), "numeric mismatch");
}
template<class F>
void expect_error(CudaAdamWErrorCode code, F&& operation) {
    try {
        operation();
    } catch (const CudaAdamWError& e) {
        require(e.code() == code, "unexpected error code");
        return;
    }
    require(false, "expected typed failure");
}

void test_updates() {
    const float b1 = 0.9f, b2 = 0.999f, eps = 1e-8f, decay = 0.01f;
    auto optimizer = CudaAdamW::create(3, 0.001f, 0, b1, b2, eps, decay);
    std::vector<float> p{1.0f, -2.0f, 0.5f};
    const std::vector<float> g{0.3f, -0.7f, 0.0f};
    auto parameters = upload(p);
    auto gradient = upload(g);
    std::vector<float> m(3, 0.0f), v(3, 0.0f);
    for (std::size_t t = 1; t <= 3; ++t) {
        const float rate = t == 2 ? 0.02f : 0.001f;
        auto output = t == 2 ? optimizer.step(parameters, gradient, rate)
                             : optimizer.step(parameters, gradient);
        const auto actual = read(output);
        const auto actual_m = read(optimizer.first_moment());
        const auto actual_v = read(optimizer.second_moment());
        const auto original = read(parameters);
        require(optimizer.step_count() == t, "step count");
        for (std::size_t i = 0; i < p.size(); ++i) {
            require(original[i] == p[i], "input modified");
            m[i] = b1 * m[i] + (1.0f - b1) * g[i];
            v[i] = b2 * v[i] + (1.0f - b2) * (g[i] * g[i]);
            const double mh = m[i] / (1.0 - std::pow(double(b1), double(t)));
            const double vh = v[i] / (1.0 - std::pow(double(b2), double(t)));
            const float expected = static_cast<float>(double(p[i]) * (1.0 - double(rate) * decay) -
                double(rate) * mh / (std::sqrt(vh) + eps));
            near(actual[i], expected);
            near(actual_m[i], m[i]);
            near(actual_v[i], v[i]);
            p[i] = actual[i];
        }
        parameters = std::move(output);
    }
}

void test_failure_preserves_state() {
    auto optimizer = CudaAdamW::create(2, 0.01f);
    auto parameters = upload({1.0f, 2.0f});
    auto gradient = upload({0.25f, -0.5f});
    auto output = optimizer.step(parameters, gradient);
    const auto first = read(optimizer.first_moment());
    const auto second = read(optimizer.second_moment());
    auto bad = upload({std::numeric_limits<float>::quiet_NaN(), 1.0f});
    expect_error(CudaAdamWErrorCode::non_finite, [&] { optimizer.step(parameters, bad); });
    auto infinity = upload({1.0f, std::numeric_limits<float>::infinity()});
    expect_error(CudaAdamWErrorCode::non_finite, [&] { optimizer.step(infinity, gradient); });
    auto huge = upload({std::numeric_limits<float>::max(), 1.0f});
    expect_error(CudaAdamWErrorCode::non_finite, [&] { optimizer.step(parameters, huge); });
    auto short_input = upload({1.0f});
    expect_error(CudaAdamWErrorCode::invalid_argument, [&] { optimizer.step(parameters, short_input); });
    expect_error(CudaAdamWErrorCode::invalid_argument, [&] { optimizer.step(parameters, gradient, -1.0f); });
    require(optimizer.step_count() == 1, "failure advanced step");
    require(read(optimizer.first_moment()) == first, "failure changed first moment");
    require(read(optimizer.second_moment()) == second, "failure changed second moment");
    auto next = optimizer.step(output, gradient);
    require(next.valid() && optimizer.step_count() == 2, "recovery failed");
}

void test_creation() {
    expect_error(CudaAdamWErrorCode::invalid_argument, [] { CudaAdamW::create(1, -1.0f); });
    expect_error(CudaAdamWErrorCode::invalid_argument, [] { CudaAdamW::create(1, 0.1f, 0, 1.0f); });
    expect_error(CudaAdamWErrorCode::invalid_argument, [] { CudaAdamW::create(1, 0.1f, 0, 0.9f, 0.999f, 0.0f); });
    expect_error(CudaAdamWErrorCode::size_overflow, [] {
        CudaAdamW::create(std::numeric_limits<std::size_t>::max(), 0.1f);
    });
}
} // namespace

int main() {
    test_creation();
    int devices = 0;
    const auto status = cudaGetDeviceCount(&devices);
    if (status != cudaSuccess || devices == 0) {
        std::puts("CUDA device unavailable; GPU tests skipped");
        return 0;
    }
    cuda_ok(cudaSetDevice(0));
    test_updates();
    test_failure_preserves_state();
    return 0;
}
