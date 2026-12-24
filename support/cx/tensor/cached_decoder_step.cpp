// SPDX-License-Identifier: Apache-2.0
#include "cached_decoder_step.hpp"
#include "cpu_detail.hpp"
#include "ops.hpp"
#include <cmath>
#include <optional>
#include <utility>

namespace cx::tensor {
namespace {
Result<std::size_t> bytes(const Shape& shape) {
    auto layout=contiguous_layout(DType::f32,shape);
    if(!layout)return std::unexpected(layout.error());
    return required_bytes(*layout);
}
Result<Tensor> rotate_heads(TensorView input,std::size_t dimension,std::size_t offset,double theta,std::size_t limit) {
    auto packed=pack(input,limit);
    if(!packed)return std::unexpected(packed.error());
    auto head_count=elements({input.shape()[0],input.shape()[1]});
    if(!head_count)return std::unexpected(head_count.error());
    auto flat=reshape(packed->layout(),{*head_count,input.shape()[2],input.shape()[3]});
    if(!flat)return std::unexpected(flat.error());
    return rope(TensorView{std::move(*flat),packed->view().storage},dimension,offset,theta);
}
}
Result<Tensor> cached_decoder_step(TensorView residual,TensorView query,TensorView key,TensorView value,
    MultiheadKvCache& cache,const CachedDecoderStepWeights& weights,const CachedDecoderStepOptions& options) {
    return detail::guard([&]() -> Result<Tensor> {
        if(options.stop_token.stop_requested())return detail::fail(ErrorCode::cancelled,"Cached decoder step cancelled");
        for(auto input:{residual,query,key,value,weights.output})
            if(auto status=detail::f32_view(input);!status)return std::unexpected(status.error());
        const auto& qs=query.shape();const auto& ks=key.shape();const auto& vs=value.shape();
        const auto& rs=residual.shape();const auto& ws=weights.output.shape();
        if(qs.size()!=4||ks.size()!=4||vs.size()!=4||rs.size()!=3||ws.size()!=2||!options.query_heads||!options.depth)
            return detail::fail(ErrorCode::invalid_shape,"Cached decoder requires rank-four Q/K/V and rank-three residual");
        const auto batch=qs[0],tokens=qs[2],heads=qs[1],kv=ks[1],vd=vs[3],hidden=rs[2];
        auto merged_width=elements({heads,vd});
        if(!merged_width)return std::unexpected(merged_width.error());
        if(!batch||!tokens||!vd||!hidden||!kv||heads!=options.query_heads||heads%kv||qs[3]!=options.depth||
            ks!=Shape{batch,kv,tokens,options.depth}||vs!=Shape{batch,kv,tokens,vd}||rs!=Shape{batch,tokens,hidden}||
            ws!=Shape{*merged_width,hidden}||cache.batch()!=batch||cache.kv_heads()!=kv||
            cache.key_depth()!=options.depth||cache.value_depth()!=vd)
            return detail::fail(ErrorCode::incompatible_shape,"Cached decoder projection, residual or cache shape mismatch");
        if(tokens>cache.capacity()-cache.size())return detail::fail(ErrorCode::bounds,"Cached decoder exceeds cache capacity");
        auto out_bytes=bytes(rs);if(!out_bytes)return std::unexpected(out_bytes.error());
        if(*out_bytes>options.max_output_bytes)return detail::fail(ErrorCode::allocation,"Cached decoder output budget exceeded");
        std::size_t remaining=options.max_workspace_bytes;
        auto reserve=[&](const Shape& shape)->Result<std::size_t>{
            auto n=bytes(shape);if(!n)return std::unexpected(n.error());
            if(*n>remaining)return detail::fail(ErrorCode::allocation,"Cached decoder workspace budget exceeded");
            remaining-=*n;return *n;
        };
        auto key_bytes=reserve({batch,kv,cache.capacity(),options.depth});
        if(!key_bytes)return std::unexpected(key_bytes.error());
        auto value_bytes=reserve({batch,kv,cache.capacity(),vd});
        if(!value_bytes)return std::unexpected(value_bytes.error());
        auto merge_bytes=reserve({batch,tokens,*merged_width});
        if(!merge_bytes)return std::unexpected(merge_bytes.error());
        auto projection_bytes=reserve(rs);if(!projection_bytes)return std::unexpected(projection_bytes.error());
        if(options.rotary){
            if(!options.rotary_dimension||(options.rotary_dimension&1)||options.rotary_dimension>options.depth||
                !std::isfinite(options.rotary_theta)||options.rotary_theta<=0)
                return detail::fail(ErrorCode::invalid_data,"Invalid cached rotary dimension or theta");
            for(const auto& shape:{qs,qs,ks,ks})if(auto status=reserve(shape);!status)return std::unexpected(status.error());
        }
        auto staged=MultiheadKvCache::create(batch,kv,cache.capacity(),options.depth,vd,*key_bytes+*value_bytes);
        if(!staged)return std::unexpected(staged.error());
        if(cache.size()){
            auto oldk=cache.keys();if(!oldk)return std::unexpected(oldk.error());
            auto oldv=cache.values();if(!oldv)return std::unexpected(oldv.error());
            auto appended=staged->append(*oldk,*oldv);if(!appended)return std::unexpected(appended.error());
        }
        std::optional<Tensor> rotated_q,rotated_k;
        TensorView q=query,k=key;
        if(options.rotary){
            auto rq=rotate_heads(query,options.rotary_dimension,cache.size(),options.rotary_theta,options.max_workspace_bytes);
            if(!rq)return std::unexpected(rq.error());
            rotated_q.emplace(std::move(*rq));
            auto rk=rotate_heads(key,options.rotary_dimension,cache.size(),options.rotary_theta,options.max_workspace_bytes);
            if(!rk)return std::unexpected(rk.error());
            rotated_k.emplace(std::move(*rk));
            auto qlayout=contiguous_layout(DType::f32,qs);if(!qlayout)return std::unexpected(qlayout.error());
            auto klayout=contiguous_layout(DType::f32,ks);if(!klayout)return std::unexpected(klayout.error());
            q={std::move(*qlayout),rotated_q->view().storage};k={std::move(*klayout),rotated_k->view().storage};
        }
        auto appended=staged->append(k,value);if(!appended)return std::unexpected(appended.error());
        MultiheadAttentionOptions attention;
        attention.causal=options.causal;attention.causal_offset=cache.size();
        attention.max_bytes=remaining;attention.stop_token=options.stop_token;
        auto attended=staged->attend(q,attention);if(!attended)return std::unexpected(attended.error());
        const std::size_t permutation[]={0,2,1,3};
        auto ordered=transpose(attended->layout(),permutation);if(!ordered)return std::unexpected(ordered.error());
        auto packed=pack(TensorView{std::move(*ordered),attended->view().storage},*merge_bytes);
        if(!packed)return std::unexpected(packed.error());
        auto merged=reshape(packed->layout(),{batch,tokens,*merged_width});if(!merged)return std::unexpected(merged.error());
        auto projected=matmul(TensorView{std::move(*merged),packed->view().storage},weights.output,*projection_bytes);
        if(!projected)return std::unexpected(projected.error());
        auto output=binary(BinaryOp::add,residual,projected->view());if(!output)return std::unexpected(output.error());
        if(options.stop_token.stop_requested())return detail::fail(ErrorCode::cancelled,"Cached decoder step cancelled");
        cache=std::move(*staged);
        return output;
    });
}
} // namespace cx::tensor
