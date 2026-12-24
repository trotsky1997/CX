// SPDX-License-Identifier: Apache-2.0
#include "gguf_decoder_layer_map.hpp"
#include "gated_transformer_block.hpp"
#include "cpu_detail.hpp"
#include <cmath>
#include <limits>
#include <utility>

namespace cx::tensor {
namespace {
Result<void> matrix_shape(const GgufModelParameter& parameter,std::size_t input,std::size_t output) {
    if(parameter.descriptor.dimensions!=std::vector<std::uint64_t>{input,output}||parameter.value.shape()!=Shape{output,input})
        return detail::fail(ErrorCode::incompatible_shape,"Decoder matrix does not match explicit GGUF input/output dimensions");
    return detail::f32_view(parameter.value.view());
}
Result<void> vector_shape(const GgufModelParameter& parameter,std::size_t size) {
    if(parameter.descriptor.dimensions!=std::vector<std::uint64_t>{size}||parameter.value.shape()!=Shape{size})
        return detail::fail(ErrorCode::incompatible_shape,"Decoder normalization scale shape mismatch");
    return detail::f32_view(parameter.value.view());
}
}
GgufDecoderLayerMap::GgufDecoderLayerMap(GgufArchitectureDescriptor architecture,
    GgufModelParameter query,GgufModelParameter key,GgufModelParameter value,GgufModelParameter output,
    GgufModelParameter attention_norm,GgufModelParameter ffn_norm,GgufModelParameter gate,
    GgufModelParameter up,GgufModelParameter down,GgufDecoderLayerOptions options,std::size_t hidden,std::size_t intermediate)
    :architecture_(std::move(architecture)),query_(std::move(query)),key_(std::move(key)),value_(std::move(value)),
     output_(std::move(output)),attention_norm_(std::move(attention_norm)),ffn_norm_(std::move(ffn_norm)),
     gate_(std::move(gate)),up_(std::move(up)),down_(std::move(down)),options_(options),hidden_(hidden),intermediate_(intermediate){}
Result<GgufDecoderLayerMap> GgufDecoderLayerMap::load(const GgufModelLoader& loader,const GgufDecoderLayerNames& n,GgufDecoderLayerOptions options) {
    return detail::guard([&]() -> Result<GgufDecoderLayerMap> {
        if(!options.query_heads||!options.kv_heads||!options.depth||options.query_heads%options.kv_heads||
            !std::isfinite(options.epsilon)||options.epsilon<=0)
            return detail::fail(ErrorCode::invalid_shape,"Invalid decoder heads, depth or epsilon");
        auto qw=elements({options.query_heads,options.depth});if(!qw)return std::unexpected(qw.error());
        auto kw=elements({options.kv_heads,options.depth});if(!kw)return std::unexpected(kw.error());
        const std::string_view names[]={n.query,n.key,n.value,n.attention_output,n.attention_norm,n.feed_forward_norm,n.gate,n.up,n.down};
        for(std::size_t i=0;i<9;++i){
            if(names[i].empty())return detail::fail(ErrorCode::invalid_data,"Empty decoder tensor name");
            for(std::size_t j=0;j<i;++j)if(names[i]==names[j])return detail::fail(ErrorCode::invalid_data,"Duplicate decoder tensor name");
        }
        auto architecture=loader.architecture();if(!architecture)return std::unexpected(architecture.error());
        auto q=loader.load_parameter(n.query);if(!q)return std::unexpected(q.error());
        auto k=loader.load_parameter(n.key);if(!k)return std::unexpected(k.error());
        auto v=loader.load_parameter(n.value);if(!v)return std::unexpected(v.error());
        auto out=loader.load_parameter(n.attention_output);if(!out)return std::unexpected(out.error());
        auto an=loader.load_parameter(n.attention_norm);if(!an)return std::unexpected(an.error());
        auto fn=loader.load_parameter(n.feed_forward_norm);if(!fn)return std::unexpected(fn.error());
        auto gate=loader.load_parameter(n.gate);if(!gate)return std::unexpected(gate.error());
        auto up=loader.load_parameter(n.up);if(!up)return std::unexpected(up.error());
        auto down=loader.load_parameter(n.down);if(!down)return std::unexpected(down.error());
        const auto& qd=q->descriptor.dimensions;const auto& gd=gate->descriptor.dimensions;
        if(qd.size()!=2||gd.size()!=2||!qd[0]||!gd[1]||qd[0]>std::numeric_limits<std::size_t>::max()||gd[1]>std::numeric_limits<std::size_t>::max())
            return detail::fail(ErrorCode::invalid_shape,"Invalid decoder matrix dimensions");
        const auto hidden=static_cast<std::size_t>(qd[0]),intermediate=static_cast<std::size_t>(gd[1]);
        for(auto status:{matrix_shape(*q,hidden,*qw),matrix_shape(*k,hidden,*kw),matrix_shape(*v,hidden,*kw),
                        matrix_shape(*out,*qw,hidden),vector_shape(*an,hidden),vector_shape(*fn,hidden),
                        matrix_shape(*gate,hidden,intermediate),matrix_shape(*up,hidden,intermediate),matrix_shape(*down,intermediate,hidden)})
            if(!status)return std::unexpected(status.error());
        return GgufDecoderLayerMap(std::move(*architecture),std::move(*q),std::move(*k),std::move(*v),std::move(*out),
            std::move(*an),std::move(*fn),std::move(*gate),std::move(*up),std::move(*down),options,hidden,intermediate);
    });
}
Result<Tensor> GgufDecoderLayerMap::forward(TensorView input,std::stop_token stop) const {
    return detail::guard([&]() -> Result<Tensor> {
        if(stop.stop_requested())return detail::fail(ErrorCode::cancelled,"Decoder layer cancelled");
        if(input.shape().size()!=3||input.shape()[2]!=hidden_)
            return detail::fail(ErrorCode::incompatible_shape,"Decoder input requires [batch,tokens,hidden]");
        std::size_t remaining=options_.max_workspace_bytes;
        const std::size_t permutation[]={1,0};
        auto convert=[&](const GgufModelParameter& parameter)->Result<Tensor>{
            auto output_layout=contiguous_layout(DType::f32,{parameter.value.shape()[1],parameter.value.shape()[0]});
            if(!output_layout)return std::unexpected(output_layout.error());
            auto amount=required_bytes(*output_layout);if(!amount)return std::unexpected(amount.error());
            if(*amount>remaining)return detail::fail(ErrorCode::allocation,"Decoder projection workspace budget exceeded");
            remaining-=*amount;
            auto transposed=transpose(parameter.value.layout(),permutation);if(!transposed)return std::unexpected(transposed.error());
            return pack(TensorView{std::move(*transposed),parameter.value.view().storage},*amount);
        };
        auto q=convert(query_);if(!q)return std::unexpected(q.error());
        auto k=convert(key_);if(!k)return std::unexpected(k.error());
        auto v=convert(value_);if(!v)return std::unexpected(v.error());
        auto out=convert(output_);if(!out)return std::unexpected(out.error());
        auto gate=convert(gate_);if(!gate)return std::unexpected(gate.error());
        auto up=convert(up_);if(!up)return std::unexpected(up.error());
        auto down=convert(down_);if(!down)return std::unexpected(down.error());
        GatedTransformerWeights weights{{q->view(),k->view(),v->view(),out->view()},attention_norm_.value.view(),ffn_norm_.value.view(),
            {gate->view(),up->view(),down->view()}};
        GatedTransformerOptions options;
        options.query_heads=options_.query_heads;options.kv_heads=options_.kv_heads;options.depth=options_.depth;
        options.epsilon=options_.epsilon;options.causal=options_.causal;
        options.max_workspace_bytes=remaining;options.max_output_bytes=options_.max_output_bytes;options.stop_token=stop;
        return gated_transformer_block(input,weights,options);
    });
}
} // namespace cx::tensor
