#include <cx/tensor/cuda_matmul.hpp>
#include <cx/tensor/tensor.hpp>

#include <array>
#include <cstddef>
#include <iostream>
#include <string_view>
#include <utility>

namespace {
using namespace cx::tensor;

void json_string(std::ostream& out, std::string_view value) {
    constexpr char hex[] = "0123456789abcdef";
    out << '"';
    for (unsigned char c : value) {
        switch (c) {
        case '"': out << "\\\""; break;
        case '\\': out << "\\\\"; break;
        default:
            if (c < 0x20) {
                out << "\\u00" << hex[c >> 4] << hex[c & 15];
            } else {
                out << static_cast<char>(c);
            }
        }
    }
    out << '"';
}

int fail(std::string_view message, bool no_device = false) {
    std::cerr << "{\"ok\":false,\"backend\":\"cuda\",\"error\":";
    json_string(std::cerr, no_device ? "no_cuda_device" : "cuda_example_failed");
    std::cerr << ",\"message\":";
    json_string(std::cerr, message);
    std::cerr << "}\n";
    return no_device ? 77 : 1;
}

bool unavailable(std::string_view message) {
    return message.find("no CUDA device available") != std::string_view::npos ||
           message.find("cudaGetDeviceCount") != std::string_view::npos;
}

template<std::size_t N>
Result<Tensor> make_tensor(Shape shape, const std::array<float, N>& values) {
    return Tensor::from_bytes(DType::f32, std::move(shape),
        cx::Bytes{reinterpret_cast<const std::byte*>(values.data()),
                  N * sizeof(float)});
}
}

int main() {
    using namespace cx::tensor;
    constexpr std::size_t max_bytes = 1024 * 1024;
    const std::array<float, 6> a_values{1, 2, 3, 4, 5, 6};
    const std::array<float, 6> b_values{7, 8, 9, 10, 11, 12};
    auto a = make_tensor(Shape{2, 3}, a_values);
    auto b = make_tensor(Shape{3, 2}, b_values);
    if (!a) return fail(a.error().message);
    if (!b) return fail(b.error().message);

#ifdef CX_TENSOR_CUDA_NATIVE_TEST
    // Invalid inputs must be rejected even when no CUDA device is present.
    auto wrong_shape = cuda_matmul(a->view(), a->view(), max_bytes);
    if (wrong_shape || wrong_shape.error().code != ErrorCode::incompatible_shape)
        return fail("Expected an incompatible shape error");

    auto integer = Tensor::from_bytes(DType::i32, Shape{1, 1},
        cx::Bytes{reinterpret_cast<const std::byte*>(a_values.data()), sizeof(float)});
    if (!integer) return fail(integer.error().message);
    auto wrong_dtype = cuda_matmul(integer->view(), integer->view(), max_bytes);
    if (wrong_dtype || wrong_dtype.error().code != ErrorCode::dtype)
        return fail("Expected a dtype error");

    auto empty_a = Tensor::allocate(DType::f32, Shape{2, 0});
    auto empty_b = Tensor::allocate(DType::f32, Shape{0, 2});
    if (!empty_a) return fail(empty_a.error().message);
    if (!empty_b) return fail(empty_b.error().message);
    auto zeros = cuda_matmul(empty_a->view(), empty_b->view(), max_bytes);
    if (!zeros) return fail(zeros.error().message);
    for (std::size_t i = 0; i < 4; ++i) {
        const std::array<std::size_t, 2> index{i / 2, i % 2};
        auto value = read_f32(zeros->view(), index);
        if (!value || *value != 0.0f) return fail("Expected a zero product");
    }
#endif

    // The nonempty product requires CUDA. The API returns contiguous CPU storage.
    auto product = cuda_matmul(a->view(), b->view(), max_bytes);
    if (!product) {
        const auto& message = product.error().message;
        return fail(message, unavailable(message));
    }

    std::array<float, 4> values{};
    for (std::size_t i = 0; i < values.size(); ++i) {
        const std::array<std::size_t, 2> index{i / 2, i % 2};
        auto value = read_f32(product->view(), index);
        if (!value) return fail(value.error().message);
        values[i] = *value;
    }

#ifdef CX_TENSOR_CUDA_NATIVE_TEST
    // These small integer products and sums are exactly representable in F32.
    const std::array<float, 4> expected{58, 64, 139, 154};
    if (values != expected) return fail("Unexpected CUDA product");
#else
    std::cout << "{\"ok\":true,\"backend\":\"cuda\",\"dtype\":\"f32\","
                 "\"shape\":[2,2],\"values\":[["
              << values[0] << ',' << values[1] << "],["
              << values[2] << ',' << values[3] << "]]}\n";
#endif
    return 0;
}
