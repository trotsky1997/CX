// SPDX-License-Identifier: Apache-2.0
#include "scatter_reduce.hpp"
#include "cpu_detail.hpp"
#include <limits>

namespace cx::tensor {
namespace {
using detail::fail;

Result<void> validate(TensorView base, TensorView updates, const Indices& indices) {
    auto b = detail::f32_view(base); if (!b) return b;
    auto u = detail::f32_view(updates); if (!u) return u;
    auto count = elements(indices.shape); if (!count) return std::unexpected(count.error());
    if (*count != indices.values.size()) return fail(ErrorCode::invalid_shape, "Indices shape does not match values");
    return {};
}
float combine(float a, float b, ScatterReduceOp op) {
    switch (op) {
    case ScatterReduceOp::minimum: return (a != a || b != b) ? std::numeric_limits<float>::quiet_NaN() : (a < b ? a : b);
    case ScatterReduceOp::maximum: return (a != a || b != b) ? std::numeric_limits<float>::quiet_NaN() : (a > b ? a : b);
    case ScatterReduceOp::product: return a * b;
    case ScatterReduceOp::assign: return b;
    case ScatterReduceOp::sum: case ScatterReduceOp::mean: return a + b;
    }
    return b;
}
Result<Tensor> run(TensorView base, TensorView updates, const Indices& indices,
                   ScatterReduceOp op, bool include_base,
                   const std::vector<std::size_t>& destinations, std::size_t max_bytes) {
    auto valid = validate(base, updates, indices); if (!valid) return std::unexpected(valid.error());
    auto n = elements(base.shape()); if (!n) return std::unexpected(n.error());
    auto un = elements(updates.shape()); if (!un) return std::unexpected(un.error());
    if (*un != destinations.size()) return fail(ErrorCode::invalid_shape, "Update shape does not match indices");
    auto output = Tensor::allocate(DType::f32, base.shape(), max_bytes); if (!output) return output;
    auto packed = pack(base, max_bytes); if (!packed) return std::unexpected(packed.error());
    auto out = output->view(); auto src = packed->view();
    for (std::size_t i=0;i<*n;++i) { auto v=detail::linear(src,i); if(!v)return std::unexpected(v.error()); auto w=detail::linear(out,i,*v); if(!w)return std::unexpected(w.error()); }
    if (!include_base) for(std::size_t i=0;i<*n;++i) { auto w=detail::linear(out,i,0.0f); if(!w)return std::unexpected(w.error()); }
    std::vector<std::size_t> counts;
    if(op==ScatterReduceOp::mean) counts.assign(*n,include_base?1:0);
    for(std::size_t i=0;i<*un;++i) { auto d=destinations[i]; if(!counts.empty()) ++counts[d]; auto x=detail::linear(updates,i); if(!x)return std::unexpected(x.error()); auto old=detail::linear(output->view(),d); if(!old)return std::unexpected(old.error()); auto w=detail::linear(out,d,combine(*old,*x,op)); if(!w)return std::unexpected(w.error()); }
    if(op==ScatterReduceOp::mean) {
        for(std::size_t i=0;i<*n;++i) if(counts[i]) {
            auto value=detail::linear(output->view(),i); if(!value)return std::unexpected(value.error());
            auto written=detail::linear(out,i,*value/static_cast<float>(counts[i]));
            if(!written)return std::unexpected(written.error());
        }
    }
    return std::move(*output);
}
}

Result<Tensor> scatter_reduce(TensorView base, std::size_t axis, const Indices& indices,
                              TensorView updates, ScatterReduceOp op, bool include_base,
                              std::size_t max_bytes) {
    if (axis >= base.shape().size()) return fail(ErrorCode::invalid_shape, "Scatter axis is out of range");
    if (updates.shape().size()!=base.shape().size() || indices.shape.size()!=1 ||
        indices.shape[0]!=updates.shape()[axis]) return fail(ErrorCode::invalid_shape, "Axis scatter shapes are incompatible");
    for(std::size_t d=0;d<base.shape().size();++d) if(d!=axis && updates.shape()[d]!=base.shape()[d]) return fail(ErrorCode::invalid_shape,"Non-axis update extent mismatch");
    auto valid=validate(base,updates,indices); if(!valid)return std::unexpected(valid.error());
    std::vector<std::size_t> dst; auto un=elements(updates.shape()); if(!un)return std::unexpected(un.error()); dst.reserve(*un);
    for(std::size_t i=0;i<*un;++i) { auto c=index_from_linear(updates.shape(),i); auto ix=indices.values[c[axis]]; if(ix<0 || static_cast<std::uint64_t>(ix)>=base.shape()[axis])return fail(ErrorCode::bounds,"Scatter index out of range"); c[axis]=static_cast<std::size_t>(ix); dst.push_back(detail::linear_index(base.shape(),c)); }
    return run(base,updates,indices,op,include_base,dst,max_bytes);
}
Result<Tensor> scatter_reduce(TensorView base, const Indices& indices, TensorView updates,
                              ScatterReduceOp op, bool include_base, std::size_t max_bytes) {
    auto valid=validate(base,updates,indices); if(!valid)return std::unexpected(valid.error());
    if(indices.shape!=updates.shape())return fail(ErrorCode::invalid_shape,"Full indices shape must match updates");
    auto n=elements(base.shape()); if(!n)return std::unexpected(n.error()); auto un=elements(updates.shape()); if(!un)return std::unexpected(un.error());
    std::vector<std::size_t> dst; dst.reserve(*un);
    for(auto ix:indices.values){if(ix<0 || static_cast<std::uint64_t>(ix)>=*n)return fail(ErrorCode::bounds,"Scatter index out of range");dst.push_back(static_cast<std::size_t>(ix));}
    return run(base,updates,indices,op,include_base,dst,max_bytes);
}
} // namespace cx::tensor
