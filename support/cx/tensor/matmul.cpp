// SPDX-License-Identifier: Apache-2.0
#include "matmul.hpp"
#include "cpu_detail.hpp"
#include <cmath>
namespace cx::tensor {
Result<Tensor> matmul(TensorView a,TensorView b,std::size_t max_bytes){return detail::guard([&]()->Result<Tensor>{
    if(auto r=detail::f32_view(a);!r)return std::unexpected(r.error());if(auto r=detail::f32_view(b);!r)return std::unexpected(r.error());
    const auto& as=a.layout.shape;const auto& bs=b.layout.shape;if(as.size()<2||bs.size()<2)return detail::fail(ErrorCode::invalid_shape,"Matmul requires rank at least two");
    const auto m=as[as.size()-2],k=as.back(),n=bs.back();if(k!=bs[bs.size()-2])return detail::fail(ErrorCode::incompatible_shape,"Matmul inner dimensions differ");
    Shape ab(as.begin(),as.end()-2),bb(bs.begin(),bs.end()-2);auto batch=broadcast_shape(ab,bb);if(!batch)return std::unexpected(batch.error());
    Shape shape=*batch;shape.push_back(m);shape.push_back(n);auto output=Tensor::allocate(DType::f32,shape,max_bytes);if(!output)return std::unexpected(output.error());
    auto count=elements(shape);if(!count)return std::unexpected(count.error());auto destination=output->view();
    for(std::size_t linear=0;linear<*count;++linear){auto index=index_from_linear(shape,linear);Shape batch_index(index.begin(),index.end()-2);
        auto ai=broadcast_index(batch_index,ab),bi=broadcast_index(batch_index,bb);ai.push_back(index[batch->size()]);ai.push_back(0);bi.push_back(0);bi.push_back(index.back());double sum=0, correction=0;
        for(std::size_t inner=0;inner<k;++inner){ai.back()=inner;bi[bi.size()-2]=inner;auto av=read_f32(a,ai);if(!av)return std::unexpected(av.error());auto bv=read_f32(b,bi);if(!bv)return std::unexpected(bv.error());const double term=static_cast<double>(*av)*static_cast<double>(*bv);
            const double next=sum+term;
            // Preserve finite contributions lost to cancellation, but avoid
            // turning a valid IEEE infinity into NaN through compensation.
            if(std::isfinite(sum)&&std::isfinite(term)&&std::isfinite(next)){
                correction+=std::abs(sum)>=std::abs(term)?(sum-next)+term:(term-next)+sum;
            }else correction=0;
            sum=next;
        }
        auto result=write_f32(destination,index,static_cast<float>(sum+correction));if(!result)return std::unexpected(result.error());}
    return std::move(*output);
});}
}
