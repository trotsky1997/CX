// SPDX-License-Identifier: Apache-2.0
#include "compare.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <cstring>

namespace cx::tensor {
namespace {
Result<void> u8_view(TensorView input) {
    if (input.layout.dtype != DType::u8)
        return detail::fail(ErrorCode::dtype, "CPU operator requires u8 mask");
    auto bytes = required_bytes(input.layout);
    if (!bytes) return std::unexpected(bytes.error());
    if (*bytes > input.storage.size())
        return detail::fail(ErrorCode::bounds, "Tensor layout exceeds borrowed storage");
    return {};
}
Result<std::uint8_t> read_u8(TensorView input, std::span<const std::size_t> index) {
    auto offset = locate(input.layout, index, input.storage.size());
    if (!offset) return std::unexpected(offset.error());
    return std::to_integer<std::uint8_t>(input.storage[*offset]);
}
Result<void> write_u8(MutableTensorView output, std::span<const std::size_t> index, std::uint8_t value) {
    auto offset = locate(output.layout, index, output.storage.size());
    if (!offset) return std::unexpected(offset.error());
    output.storage[*offset] = static_cast<std::byte>(value);
    return {};
}
Result<Tensor> classify(TensorView input, bool finite_test) {
    return detail::guard([&]() -> Result<Tensor> {
        if (auto r = detail::f32_view(input); !r) return std::unexpected(r.error());
        auto output = Tensor::allocate(DType::u8, input.layout.shape);
        if (!output) return std::unexpected(output.error());
        auto count = elements(input.layout.shape);
        if (!count) return std::unexpected(count.error());
        auto destination = output->view();
        for (std::size_t i = 0; i < *count; ++i) {
            auto index = index_from_linear(input.layout.shape, i);
            auto value = read_f32(input, index);
            if (!value) return std::unexpected(value.error());
            const bool result = finite_test ? std::isfinite(*value) : std::isnan(*value);
            if (auto r = write_u8(destination, index, result ? 1 : 0); !r) return std::unexpected(r.error());
        }
        return std::move(*output);
    });
}
bool apply(CompareOp op, float a, float b) {
    switch (op) {
    case CompareOp::eq: return a == b;
    case CompareOp::ne: return a != b;
    case CompareOp::lt: return a < b;
    case CompareOp::le: return a <= b;
    case CompareOp::gt: return a > b;
    case CompareOp::ge: return a >= b;
    }
    return false;
}
}

Result<Tensor> compare(CompareOp op, TensorView lhs, TensorView rhs) {
    return detail::guard([&]() -> Result<Tensor> {
        if (static_cast<unsigned>(op) > static_cast<unsigned>(CompareOp::ge))
            return detail::fail(ErrorCode::unsupported, "Unknown comparison operator");
        if (auto r = detail::f32_view(lhs); !r) return std::unexpected(r.error());
        if (auto r = detail::f32_view(rhs); !r) return std::unexpected(r.error());
        auto shape = broadcast_shape(lhs.layout.shape, rhs.layout.shape);
        if (!shape) return std::unexpected(shape.error());
        auto output = Tensor::allocate(DType::u8, *shape);
        if (!output) return std::unexpected(output.error());
        auto count = elements(*shape);
        if (!count) return std::unexpected(count.error());
        auto destination = output->view();
        for (std::size_t i = 0; i < *count; ++i) {
            auto index = index_from_linear(*shape, i);
            auto a = read_f32(lhs, broadcast_index(index, lhs.layout.shape));
            if (!a) return std::unexpected(a.error());
            auto b = read_f32(rhs, broadcast_index(index, rhs.layout.shape));
            if (!b) return std::unexpected(b.error());
            if (auto r = write_u8(destination, index, apply(op, *a, *b) ? 1 : 0); !r)
                return std::unexpected(r.error());
        }
        return std::move(*output);
    });
}

Result<Tensor> where(TensorView mask, TensorView when_true, TensorView when_false) {
    return detail::guard([&]() -> Result<Tensor> {
        if (auto r = u8_view(mask); !r) return std::unexpected(r.error());
        if (auto r = detail::f32_view(when_true); !r) return std::unexpected(r.error());
        if (auto r = detail::f32_view(when_false); !r) return std::unexpected(r.error());
        auto shape = broadcast_shape(mask.layout.shape, when_true.layout.shape);
        if (!shape) return std::unexpected(shape.error());
        shape = broadcast_shape(*shape, when_false.layout.shape);
        if (!shape) return std::unexpected(shape.error());
        auto output = Tensor::allocate(DType::f32, *shape);
        if (!output) return std::unexpected(output.error());
        auto count = elements(*shape);
        if (!count) return std::unexpected(count.error());
        auto destination = output->view();
        for (std::size_t i = 0; i < *count; ++i) {
            auto index = index_from_linear(*shape, i);
            auto selected = read_u8(mask, broadcast_index(index, mask.layout.shape));
            if (!selected) return std::unexpected(selected.error());
            auto branch = selected
                ? read_f32(when_true, broadcast_index(index, when_true.layout.shape))
                : read_f32(when_false, broadcast_index(index, when_false.layout.shape));
            if (!branch) return std::unexpected(branch.error());
            if (auto r = write_f32(destination, index, *branch); !r) return std::unexpected(r.error());
        }
        return std::move(*output);
    });
}
Result<Tensor> isfinite(TensorView input) { return classify(input, true); }
Result<Tensor> isnan(TensorView input) { return classify(input, false); }
} // namespace cx::tensor
