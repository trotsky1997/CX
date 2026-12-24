#include <cx/tensor/cuda_rope.hpp>

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

using namespace cx::tensor;

namespace {

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        ++failures;
    }
}

void golden_batch() {
    const std::array<std::size_t, 3> shape{2, 2, 6};
    auto input = Tensor::allocate(DType::f32, shape);
    if (!input) {
        expect(false, "allocate batch input");
        return;
    }
    const std::array<float, 24> values{
        1, 0, 1, 0, 7, 8,
        1, 0, 1, 0, 9, 10,
        1, 0, 1, 0, 11, 12,
        1, 0, 1, 0, 13, 14
    };
    std::memcpy(input->view().storage.data(), values.data(), sizeof(values));
    auto result = cuda_rope(input->view(), 4, 0, 10000.0);
    if (!result) {
        expect(false, "CUDA RoPE batch execution");
        return;
    }
    // Position zero is unchanged. At position one the pair angles are
    // 1 and 0.01 radians, respectively. The position resets per batch.
    const std::array<float, 24> golden{
        1, 0, 1, 0, 7, 8,
        0.540302306f, 0.841470985f, 0.999950000f, 0.009999833f, 9, 10,
        1, 0, 1, 0, 11, 12,
        0.540302306f, 0.841470985f, 0.999950000f, 0.009999833f, 13, 14
    };
    std::array<float, 24> actual{};
    std::memcpy(actual.data(), result->view().storage.data(), sizeof(actual));
    for (std::size_t i = 0; i < actual.size(); ++i)
        expect(std::fabs(actual[i] - golden[i]) <= 2e-6f, "batch golden value");
}

void golden_offset() {
    const std::array<std::size_t, 2> shape{1, 4};
    auto input = Tensor::allocate(DType::f32, shape);
    if (!input) {
        expect(false, "allocate offset input");
        return;
    }
    const std::array<float, 4> values{0, 1, 0, 1};
    std::memcpy(input->view().storage.data(), values.data(), sizeof(values));
    auto result = cuda_rope(input->view(), 4, 1, 10000.0);
    if (!result) {
        expect(false, "CUDA RoPE offset execution");
        return;
    }
    const std::array<float, 4> golden{-0.841470985f, 0.540302306f,
                                      -0.009999833f, 0.999950000f};
    std::array<float, 4> actual{};
    std::memcpy(actual.data(), result->view().storage.data(), sizeof(actual));
    for (std::size_t i = 0; i < actual.size(); ++i)
        expect(std::fabs(actual[i] - golden[i]) <= 2e-6f, "offset golden value");
    auto identity = cuda_rope(input->view(), 0, 1, 10000.0);
    if (identity) {
        expect(std::memcmp(identity->view().storage.data(), values.data(), sizeof(values)) == 0,
               "zero rotary dimension copies input");
    } else {
        expect(false, "zero rotary dimension execution");
    }
    expect(!cuda_rope(input->view(), 3, 0, 10000.0), "reject odd dimension");
    expect(!cuda_rope(input->view(), 6, 0, 10000.0), "reject oversized dimension");
    expect(!cuda_rope(input->view(), 4, 0, 0.0), "reject zero theta");
    expect(!cuda_rope(input->view(), 4, 0, std::numeric_limits<double>::quiet_NaN()), "reject NaN theta");
    expect(!cuda_rope(input->view(), 4, 0, 10000.0, -1), "reject negative device");
}

void unsupported_shapes() {
    const std::array<std::size_t, 1> shape{4};
    auto input = Tensor::allocate(DType::f32, shape);
    if (!input) {
        expect(false, "allocate rank one input");
        return;
    }
    expect(!cuda_rope(input->view(), 4, 0, 10000.0), "reject rank one");
    const std::array<std::size_t, 4> shape4{1, 1, 1, 4};
    auto input4 = Tensor::allocate(DType::f32, shape4);
    if (!input4) {
        expect(false, "allocate rank four input");
        return;
    }
    expect(!cuda_rope(input4->view(), 4, 0, 10000.0), "reject rank four");
}

} // namespace

int main() {
    golden_batch();
    golden_offset();
    unsupported_shapes();
    return failures ? 1 : 0;
}
