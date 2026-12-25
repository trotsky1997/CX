#include "layout.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace cx::tensor {
namespace {

Error error(ErrorCode code, const char* message) { return {code, message}; }

bool add_overflow(std::size_t a, std::size_t b, std::size_t& out) {
    if (b > std::numeric_limits<std::size_t>::max() - a) return true;
    out = a + b;
    return false;
}

bool mul_overflow(std::size_t a, std::size_t b, std::size_t& out) {
    if (a && b > std::numeric_limits<std::size_t>::max() / a) return true;
    out = a * b;
    return false;
}

Result<void> check_rank(const Shape& shape) {
    if (shape.size() > max_rank) return std::unexpected(error(ErrorCode::invalid_shape, "rank exceeds maximum"));
    return {};
}

} // namespace

std::size_t element_size(DType dtype) noexcept {
    switch (dtype) {
    case DType::f32: case DType::i32: return 4;
    case DType::f64: case DType::i64: return 8;
    case DType::f16: case DType::bf16: return 2;
    case DType::i8: case DType::u8: return 1;
    }
    return 0;
}

Result<std::size_t> elements(const Shape& shape) {
    if (auto r = check_rank(shape); !r) return std::unexpected(r.error());
    if (std::find(shape.begin(),shape.end(),0)!=shape.end()) return std::size_t{0};
    std::size_t count = 1;
    for (auto dim : shape) {
        if (mul_overflow(count, dim, count)) return std::unexpected(error(ErrorCode::overflow, "element count overflow"));
    }
    return count;
}

Result<Layout> contiguous_layout(DType dtype, Shape shape) {
    if (!element_size(dtype)) return std::unexpected(error(ErrorCode::dtype, "unknown dtype"));
    if (auto n = elements(shape); !n) return std::unexpected(n.error());
    Layout out{dtype, std::move(shape), {}, 0};
    out.strides.resize(out.shape.size());
    std::size_t stride = element_size(dtype);
    for (std::size_t i = out.shape.size(); i-- > 0;) {
        out.strides[i] = stride;
        if (mul_overflow(stride, out.shape[i], stride))
            return std::unexpected(error(ErrorCode::overflow, "stride overflow"));
    }
    return out;
}

Result<std::size_t> required_bytes(const Layout& layout) {
    const auto size = element_size(layout.dtype);
    if (!size) return std::unexpected(error(ErrorCode::dtype, "unknown dtype"));
    if (layout.strides.size() != layout.shape.size())
        return std::unexpected(error(ErrorCode::invalid_shape, "stride count differs from rank"));
    if (auto n = elements(layout.shape); !n) return std::unexpected(n.error());
    if (std::find(layout.shape.begin(), layout.shape.end(), 0) != layout.shape.end()) return layout.offset;
    std::size_t end = layout.offset;
    for (std::size_t i = 0; i < layout.shape.size(); ++i) {
        std::size_t term;
        if (mul_overflow(layout.shape[i] - 1, layout.strides[i], term) || add_overflow(end, term, end))
            return std::unexpected(error(ErrorCode::overflow, "reachable offset overflow"));
    }
    if (add_overflow(end, size, end)) return std::unexpected(error(ErrorCode::overflow, "storage size overflow"));
    return end;
}

bool is_contiguous(const Layout& layout) {
    if (layout.shape.size() > max_rank || layout.strides.size() != layout.shape.size() || !element_size(layout.dtype)) return false;
    std::size_t expected = element_size(layout.dtype);
    for (std::size_t i = layout.shape.size(); i-- > 0;) {
        const auto dim = layout.shape[i];
        if (dim > 1 && layout.strides[i] != expected) return false;
        if (mul_overflow(expected, dim, expected)) return false;
    }
    return true;
}

Result<std::size_t> locate(const Layout& layout, std::span<const std::size_t> index, std::size_t storage_size) {
    if (index.size() != layout.shape.size() || layout.strides.size() != layout.shape.size() || layout.shape.size() > max_rank)
        return std::unexpected(error(ErrorCode::index, "index rank or stride count mismatch"));
    if (!element_size(layout.dtype)) return std::unexpected(error(ErrorCode::dtype, "unknown dtype"));
    std::size_t address = layout.offset;
    for (std::size_t i = 0; i < index.size(); ++i) {
        if (index[i] >= layout.shape[i]) return std::unexpected(error(ErrorCode::bounds, "index outside dimension"));
        std::size_t term;
        if (mul_overflow(index[i], layout.strides[i], term) || add_overflow(address, term, address))
            return std::unexpected(error(ErrorCode::overflow, "index offset overflow"));
    }
    std::size_t end;
    if (add_overflow(address, element_size(layout.dtype), end))
        return std::unexpected(error(ErrorCode::overflow, "element end overflow"));
    if (end > storage_size) return std::unexpected(error(ErrorCode::bounds, "element exceeds storage"));
    return address;
}

Result<Layout> reshape(const Layout& layout, Shape shape) {
    // Like transpose and slice, validate the full reachable byte extent.
    if (auto extent = required_bytes(layout); !extent) return std::unexpected(extent.error());
    auto old_count = elements(layout.shape);
    if (!old_count) return std::unexpected(old_count.error());
    auto new_count = elements(shape);
    if (!new_count) return std::unexpected(new_count.error());
    if (*old_count != *new_count) return std::unexpected(error(ErrorCode::invalid_shape, "reshape changes element count"));
    if (!is_contiguous(layout)) return std::unexpected(error(ErrorCode::noncontiguous, "reshape requires contiguous layout"));
    auto out = contiguous_layout(layout.dtype, std::move(shape));
    if (!out) return std::unexpected(out.error());
    out->offset = layout.offset;
    return out;
}

Result<Layout> transpose(const Layout& layout, std::span<const std::size_t> permutation) {
    if (auto extent=required_bytes(layout); !extent) return std::unexpected(extent.error());
    if (layout.shape.size() > max_rank || layout.strides.size() != layout.shape.size() || permutation.size() != layout.shape.size())
        return std::unexpected(error(ErrorCode::invalid_shape, "permutation rank mismatch"));
    std::vector<bool> seen(permutation.size());
    Layout out{layout.dtype, {}, {}, layout.offset};
    for (auto axis : permutation) {
        if (axis >= permutation.size() || seen[axis]) return std::unexpected(error(ErrorCode::invalid_axis, "permutation is not a bijection"));
        seen[axis] = true;
        out.shape.push_back(layout.shape[axis]);
        out.strides.push_back(layout.strides[axis]);
    }
    return out;
}

Result<Layout> slice(const Layout& layout, std::size_t axis, std::size_t first, std::size_t last, std::size_t step) {
    if (auto extent=required_bytes(layout); !extent) return std::unexpected(extent.error());
    if (layout.shape.size() > max_rank || layout.strides.size() != layout.shape.size())
        return std::unexpected(error(ErrorCode::invalid_shape, "stride count differs from rank"));
    if (axis >= layout.shape.size()) return std::unexpected(error(ErrorCode::invalid_axis, "slice axis outside rank"));
    if (!step) return std::unexpected(error(ErrorCode::invalid_shape, "slice step must be positive"));
    if (first > last || last > layout.shape[axis]) return std::unexpected(error(ErrorCode::bounds, "invalid slice range"));
    Layout out = layout;
    const auto length = (last - first) / step + ((last - first) % step != 0);
    out.shape[axis] = length;
    // No element address exists in an empty result. Keep the already
    // validated parent offset rather than displacing beyond the allocation
    // (e.g. a zero-length tail of a strided, nonzero-offset subview).
    if (std::find(out.shape.begin(), out.shape.end(), 0) == out.shape.end()) {
        std::size_t displacement;
        if (mul_overflow(first, out.strides[axis], displacement) || add_overflow(out.offset, displacement, out.offset))
            return std::unexpected(error(ErrorCode::overflow, "slice offset overflow"));
    }
    if (mul_overflow(out.strides[axis], step, out.strides[axis]))
        return std::unexpected(error(ErrorCode::overflow, "slice stride overflow"));
    return out;
}

Result<Shape> broadcast_shape(const Shape& a, const Shape& b) {
    if (a.size() > max_rank || b.size() > max_rank) return std::unexpected(error(ErrorCode::invalid_shape, "rank exceeds maximum"));
    const auto rank = std::max(a.size(), b.size());
    Shape out(rank);
    for (std::size_t i = 0; i < rank; ++i) {
        const auto ai = i < a.size() ? a[a.size() - 1 - i] : 1;
        const auto bi = i < b.size() ? b[b.size() - 1 - i] : 1;
        if (ai != bi && ai != 1 && bi != 1) return std::unexpected(error(ErrorCode::incompatible_shape, "shapes cannot broadcast"));
        out[rank - 1 - i] = ai == 1 ? bi : ai;
    }
    return out;
}

Shape broadcast_index(std::span<const std::size_t> output_index, const Shape& input_shape) {
    Shape out(input_shape.size());
    if (input_shape.size() > output_index.size()) return {};
    const auto lead = output_index.size() - input_shape.size();
    for (std::size_t i = 0; i < input_shape.size(); ++i)
        out[i] = input_shape[i] == 1 ? 0 : output_index[lead + i];
    return out;
}

Shape index_from_linear(const Shape& shape, std::size_t linear) {
    Shape out(shape.size());
    for (std::size_t i = shape.size(); i-- > 0;) {
        if (shape[i]) { out[i] = linear % shape[i]; linear /= shape[i]; }
    }
    return out;
}

} // namespace cx::tensor
