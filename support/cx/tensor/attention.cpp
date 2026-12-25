// SPDX-License-Identifier: Apache-2.0
#include "attention.hpp"
#include "cpu_detail.hpp"
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
namespace cx::tensor {
namespace {
void add_term(double term,double& sum,double& correction) {
    const double next=sum+term;
    if(std::isfinite(sum)&&std::isfinite(term))
        correction+=std::abs(sum)>=std::abs(term)?(sum-next)+term:(term-next)+sum;
    else correction=0;
    sum=next;
}
Shape position(TensorView view,std::size_t batch,std::size_t row,std::size_t feature){return view.layout.shape.size()==3?Shape{batch,row,feature}:Shape{row,feature};} }
Result<Tensor> scaled_dot_product_attention(TensorView q,TensorView k,TensorView v,AttentionOptions options){return detail::guard([&]()->Result<Tensor>{
    for(auto input:{q,k,v}){if(auto status=detail::f32_view(input);!status)return std::unexpected(status.error());if(input.layout.shape.size()!=2&&input.layout.shape.size()!=3)return detail::fail(ErrorCode::invalid_shape,"Attention input rank must be two or three");}
    const auto batch=[](TensorView input){return input.layout.shape.size()==3?input.layout.shape[0]:std::size_t(1);};
    const auto batches=batch(q),queries=q.layout.shape[q.layout.shape.size()-2],keys=k.layout.shape[k.layout.shape.size()-2],features=q.layout.shape.back(),outputs=v.layout.shape.back();
    if(!features)return detail::fail(ErrorCode::invalid_shape,"Attention query/key feature width must be positive");
    if(batch(k)!=batches||batch(v)!=batches||k.layout.shape.back()!=features||v.layout.shape[v.layout.shape.size()-2]!=keys)return detail::fail(ErrorCode::incompatible_shape,"Attention batch, query/key features, or key/value sequence lengths differ");
    if(options.causal&&queries&&options.causal_offset>std::numeric_limits<std::size_t>::max()-(queries-1))return detail::fail(ErrorCode::overflow,"Attention causal query position overflows");
    const Shape scores_shape{batches,queries,keys};if(options.additive_mask){if(auto status=detail::f32_view(*options.additive_mask);!status)return std::unexpected(status.error());auto shape=broadcast_shape(scores_shape,options.additive_mask->layout.shape);if(!shape||*shape!=scores_shape)return detail::fail(ErrorCode::incompatible_shape,"Attention mask does not broadcast to [batch, query, key]");}
    const Shape output_shape=q.layout.shape.size()==3?Shape{batches,queries,outputs}:Shape{queries,outputs};auto result=Tensor::allocate(DType::f32,output_shape,options.max_bytes);if(!result)return std::unexpected(result.error());
    if(!batches||!queries||!outputs||!keys)return std::move(*result);const auto output_bytes=result->view().storage.size();
    if(keys>(options.max_bytes-output_bytes)/(sizeof(double)+sizeof(std::uint8_t)))return detail::fail(ErrorCode::allocation,"Attention score-row workspace exceeds its byte budget");
    std::vector<double> scores(keys);std::vector<std::uint8_t> allowed(keys);auto destination=result->view();const auto scale=1.0/std::sqrt(static_cast<double>(features));const auto inf=std::numeric_limits<double>::infinity();
    for(std::size_t b=0;b<batches;++b)for(std::size_t row=0;row<queries;++row){double maximum=-inf;std::size_t count=0,positive=0;bool nan=false;
        for(std::size_t j=0;j<keys;++j){allowed[j]=0;scores[j]=-inf;if(options.causal&&j>options.causal_offset+row)continue;float mask=0;
            if(options.additive_mask){auto index=broadcast_index(std::array<std::size_t,3>{b,row,j},options.additive_mask->layout.shape);auto value=read_f32(*options.additive_mask,index);if(!value)return std::unexpected(value.error());mask=*value;if(mask==-std::numeric_limits<float>::infinity())continue;}
            double dot=0,dot_correction=0;for(std::size_t f=0;f<features;++f){auto a=read_f32(q,position(q,b,row,f));if(!a)return std::unexpected(a.error());auto c=read_f32(k,position(k,b,j,f));if(!c)return std::unexpected(c.error());add_term(static_cast<double>(*a)*static_cast<double>(*c),dot,dot_correction);}
            const double score=(dot+dot_correction)*scale+mask;scores[j]=score;allowed[j]=1;++count;nan=nan||std::isnan(score);positive+=score==inf;if(score>maximum)maximum=score;}
        if(count&&!nan){double denominator=0;if(!positive&&maximum!=-inf)for(std::size_t j=0;j<keys;++j)if(allowed[j])denominator+=std::exp(scores[j]-maximum);
            for(std::size_t j=0;j<keys;++j)if(allowed[j])scores[j]=positive?(scores[j]==inf?1.0/static_cast<double>(positive):0.0):maximum==-inf?1.0/static_cast<double>(count):std::exp(scores[j]-maximum)/denominator;}
        for(std::size_t f=0;f<outputs;++f){double value=0,correction=0;if(nan)value=std::numeric_limits<double>::quiet_NaN();else for(std::size_t j=0;j<keys;++j)if(allowed[j]){auto element=read_f32(v,position(v,b,j,f));if(!element)return std::unexpected(element.error());add_term(scores[j]*static_cast<double>(*element),value,correction);}
            auto written=write_f32(destination,position(destination,b,row,f),static_cast<float>(value+correction));if(!written)return std::unexpected(written.error());}}
    return std::move(*result);
});}
}
