#include "index_ops.hpp"
#include "cpu_detail.hpp"
#include <utility>
#include <algorithm>
#include <numeric>
#include <cmath>

namespace cx::tensor {
namespace {

Result<void> check_axis(TensorView input, std::size_t axis) {
    auto status = detail::f32_view(input);
    if (!status) return status;
    if (axis >= input.shape().size())
        return detail::fail(ErrorCode::invalid_axis, "Axis outside tensor rank");
    return {};
}

Result<void> check_indices(std::span<const std::int64_t> indices, std::size_t extent) {
    for (auto i : indices) {
        if (i < 0 || std::cmp_greater_equal(i, extent))
            return detail::fail(ErrorCode::index, "Index outside axis extent");
    }
    return {};
}

Result<void> check_shape(const Shape& actual, const Shape& expected) {
    if (actual != expected)
        return detail::fail(ErrorCode::incompatible_shape, "Unexpected tensor shape");
    return {};
}

Result<Tensor> copy_tensor(TensorView input, std::size_t max_bytes) {
    auto out = Tensor::allocate(DType::f32, input.shape(), max_bytes);
    if (!out) return std::unexpected(out.error());
    auto count = elements(input.shape());
    if (!count) return std::unexpected(count.error());
    auto dst = out->view();
    for (std::size_t n = 0; n < *count; ++n) {
        auto index = index_from_linear(input.shape(), n);
        auto value = read_f32(input, index);
        if (!value) return std::unexpected(value.error());
        auto written = write_f32(dst, index, *value);
        if (!written) return std::unexpected(written.error());
    }
    return std::move(*out);
}

} // namespace

Result<Tensor> gather(TensorView input, std::size_t axis, const Indices& indices,
                      std::size_t max_bytes) {
    return detail::guard([&]() -> Result<Tensor> {
        auto status = check_axis(input, axis);
        if (!status) return std::unexpected(status.error());
        if (indices.shape.size() != input.shape().size())
            return detail::fail(ErrorCode::incompatible_shape, "Gather rank mismatch");
        auto count = elements(indices.shape);
        if (!count) return std::unexpected(count.error());
        if (*count != indices.values.size())
            return detail::fail(ErrorCode::invalid_data, "Index count does not match shape");
        for (std::size_t d = 0; d < indices.shape.size(); ++d)
            if (d != axis && indices.shape[d] > input.shape()[d])
                return detail::fail(ErrorCode::incompatible_shape, "Gather dimension exceeds input");
        status = check_indices(indices.span(), input.shape()[axis]);
        if (!status) return std::unexpected(status.error());
        auto out = Tensor::allocate(DType::f32, indices.shape, max_bytes);
        if (!out) return std::unexpected(out.error());
        auto dst = out->view();
        for (std::size_t n = 0; n < *count; ++n) {
            auto index = index_from_linear(indices.shape, n);
            auto src = index;
            src[axis] = static_cast<std::size_t>(indices.values[n]);
            auto value = read_f32(input, src);
            if (!value) return std::unexpected(value.error());
            auto written = write_f32(dst, index, *value);
            if (!written) return std::unexpected(written.error());
        }
        return std::move(*out);
    });
}

Result<Tensor> index_select(TensorView input, std::size_t axis,
                           std::span<const std::int64_t> indices, std::size_t max_bytes) {
    return detail::guard([&]() -> Result<Tensor> {
        auto status = check_axis(input, axis);
        if (!status) return std::unexpected(status.error());
        status = check_indices(indices, input.shape()[axis]);
        if (!status) return std::unexpected(status.error());
        Shape shape = input.shape();
        shape[axis] = indices.size();
        auto count = elements(shape);
        if (!count) return std::unexpected(count.error());
        auto out = Tensor::allocate(DType::f32, shape, max_bytes);
        if (!out) return std::unexpected(out.error());
        auto dst = out->view();
        for (std::size_t n = 0; n < *count; ++n) {
            auto index = index_from_linear(shape, n);
            auto src = index;
            src[axis] = static_cast<std::size_t>(indices[index[axis]]);
            auto value = read_f32(input, src);
            if (!value) return std::unexpected(value.error());
            auto written = write_f32(dst, index, *value);
            if (!written) return std::unexpected(written.error());
        }
        return std::move(*out);
    });
}

Result<Tensor> scatter_add(TensorView base, std::size_t axis,
                          std::span<const std::int64_t> indices, TensorView updates,
                          std::size_t max_bytes) {
    return detail::guard([&]() -> Result<Tensor> {
        auto status = check_axis(base, axis);
        if (!status) return std::unexpected(status.error());
        status = detail::f32_view(updates);
        if (!status) return std::unexpected(status.error());
        status = check_indices(indices, base.shape()[axis]);
        if (!status) return std::unexpected(status.error());
        Shape expected = base.shape();
        expected[axis] = indices.size();
        status = check_shape(updates.shape(), expected);
        if (!status) return std::unexpected(status.error());
        auto count = elements(expected);
        if (!count) return std::unexpected(count.error());
        auto out = copy_tensor(base, max_bytes);
        if (!out) return std::unexpected(out.error());
        if (!*count) return std::move(*out);
        // Group the shared axis list once. Ties keep original update
        // positions, preserving per-destination row-major summation order.
        if (indices.size() > default_max_bytes / sizeof(std::size_t))
            return detail::fail(ErrorCode::allocation, "Scatter index order workspace exceeds byte budget");
        std::vector<std::size_t> order(indices.size());
        std::iota(order.begin(),order.end(),0);
        std::sort(order.begin(),order.end(),[&](std::size_t a,std::size_t b){
            return indices[a]==indices[b]?a<b:indices[a]<indices[b];
        });
        Shape outer_shape=base.shape();outer_shape.erase(outer_shape.begin()+axis);
        auto outer_count=elements(outer_shape);
        if(!outer_count)return std::unexpected(outer_count.error());
        auto dst = out->view();
        for (std::size_t row=0;row<*outer_count;++row) {
            auto outer=index_from_linear(outer_shape,row);
            for (std::size_t first=0;first<order.size();) {
                const auto coordinate=static_cast<std::size_t>(indices[order[first]]);
                auto target=detail::axis_index(base.shape(),axis,outer,coordinate);
                auto old=read_f32(base,target);if(!old)return std::unexpected(old.error());
                double sum=*old,correction=0;
                std::size_t last=first;
                do {
                    auto index=detail::axis_index(expected,axis,outer,order[last]);
                    auto value=read_f32(updates,index);if(!value)return std::unexpected(value.error());
                    const double term=*value,next=sum+term;
                    if(std::isfinite(sum)&&std::isfinite(term)&&std::isfinite(next))
                        correction+=std::abs(sum)>=std::abs(term)?(sum-next)+term:(term-next)+sum;
                    else correction=0;
                    sum=next;
                    ++last;
                } while(last<order.size()&&indices[order[last]]==indices[order[first]]);
                auto written=write_f32(dst,target,static_cast<float>(sum+correction));
                if(!written)return std::unexpected(written.error());
                first=last;
            }
        }
        return std::move(*out);
    });
}

Result<Tensor> slice_assign(TensorView base, std::size_t axis,
                            std::size_t first, std::size_t last, std::size_t step,
                            TensorView values, std::size_t max_bytes) {
    return detail::guard([&]() -> Result<Tensor> {
        auto status = check_axis(base, axis);
        if (!status) return std::unexpected(status.error());
        status = detail::f32_view(values);
        if (!status) return std::unexpected(status.error());
        if (step == 0)
            return detail::fail(ErrorCode::unsupported, "Slice step must be positive");
        if (first > last || last > base.shape()[axis])
            return detail::fail(ErrorCode::bounds, "Invalid half-open slice bounds");
        Shape expected = base.shape();
        expected[axis] = first == last ? 0 : 1 + (last - first - 1) / step;
        status = check_shape(values.shape(), expected);
        if (!status) return std::unexpected(status.error());
        auto count = elements(expected);
        if (!count) return std::unexpected(count.error());
        auto out = copy_tensor(base, max_bytes);
        if (!out) return std::unexpected(out.error());
        auto dst = out->view();
        for (std::size_t n = 0; n < *count; ++n) {
            auto index = index_from_linear(expected, n);
            auto target = index;
            target[axis] = first + index[axis] * step;
            auto value = read_f32(values, index);
            if (!value) return std::unexpected(value.error());
            auto written = write_f32(dst, target, *value);
            if (!written) return std::unexpected(written.error());
        }
        return std::move(*out);
    });
}

} // namespace cx::tensor
