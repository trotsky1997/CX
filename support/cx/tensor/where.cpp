// SPDX-License-Identifier: Apache-2.0
#include "where.hpp"
#include "cpu_detail.hpp"
#include <cstring>

namespace cx::tensor {
namespace {
Result<void> mask_view(TensorView input) {
    if (input.layout.dtype != DType::u8)
        return detail::fail(ErrorCode::dtype, "where requires a u8 mask");
    return detail::view_status(input);
}
Result<void> branch_view(TensorView input) {
    return detail::view_status(input);
}
Result<std::size_t> byte_offset(TensorView input, std::span<const std::size_t> index) {
    return locate(input.layout, index, input.storage.size());
}
}

Result<Tensor> where(TensorView mask, TensorView when_true, TensorView when_false,
                     std::size_t max_bytes) {
    return detail::guard([&]() -> Result<Tensor> {
        if (auto r = mask_view(mask); !r) return std::unexpected(r.error());
        if (when_true.layout.dtype != when_false.layout.dtype)
            return detail::fail(ErrorCode::dtype, "where branches must have matching dtypes");
        if (auto r = branch_view(when_true); !r) return std::unexpected(r.error());
        if (auto r = branch_view(when_false); !r) return std::unexpected(r.error());
        auto shape = broadcast_shape(mask.layout.shape, when_true.layout.shape);
        if (!shape) return std::unexpected(shape.error());
        shape = broadcast_shape(*shape, when_false.layout.shape);
        if (!shape) return std::unexpected(shape.error());
        auto output = Tensor::allocate(when_true.layout.dtype, *shape, max_bytes);
        if (!output) return std::unexpected(output.error());
        auto count = elements(*shape);
        if (!count) return std::unexpected(count.error());
        const auto item_size = element_size(when_true.layout.dtype);
        auto destination = output->view();
        for (std::size_t i = 0; i < *count; ++i) {
            auto index = index_from_linear(*shape, i);
            auto mi = broadcast_index(index, mask.layout.shape);
            auto mo = byte_offset(mask, mi);
            if (!mo) return std::unexpected(mo.error());
            const bool selected = std::to_integer<std::uint8_t>(mask.storage[*mo]) != 0;
            TensorView source = selected ? when_true : when_false;
            auto si = broadcast_index(index, source.layout.shape);
            auto so = byte_offset(source, si);
            if (!so) return std::unexpected(so.error());
            auto out = locate(destination.layout, index, destination.storage.size());
            if (!out) return std::unexpected(out.error());
            std::memcpy(destination.storage.data() + *out, source.storage.data() + *so, item_size);
        }
        return std::move(*output);
    });
}

Result<Tensor> where(TensorView mask, TensorView when_true, TensorView when_false) {
    return where(mask,when_true,when_false,default_max_bytes);
}

Result<Tensor> masked_fill_f32(TensorView input, TensorView mask, float value,
                               std::size_t max_bytes) {
    return detail::guard([&]() -> Result<Tensor> {
        if (input.layout.dtype != DType::f32)
            return detail::fail(ErrorCode::dtype, "masked_fill_f32 requires an f32 input");
        // The fill scalar is borrowed only during the synchronous byte-copy.
        // max_bytes bounds the owning output, including an empty result.
        const TensorView fill{Layout{DType::f32, {}, {}, 0},
                              std::as_bytes(std::span(&value, 1))};
        return where(mask, fill, input, max_bytes);
    });
}

} // namespace cx::tensor
