// SPDX-License-Identifier: Apache-2.0
#include "compare.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <cstring>

namespace cx::tensor {
namespace {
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

Result<Tensor> isfinite(TensorView input) { return classify(input, true); }
Result<Tensor> isnan(TensorView input) { return classify(input, false); }
} // namespace cx::tensor
