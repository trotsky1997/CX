// SPDX-License-Identifier: Apache-2.0
#include "reduce.hpp"
#include "cpu_detail.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
namespace cx::tensor {
Result<Tensor> reduce(TensorView input,ReduceOp op,std::optional<std::size_t> axis,bool keep_dims){return detail::guard([&]()->Result<Tensor>{
    if(static_cast<unsigned>(op)>static_cast<unsigned>(ReduceOp::minimum))return detail::fail(ErrorCode::unsupported,"Unknown reduction operator");
    if(auto r=detail::f32_view(input);!r)return std::unexpected(r.error());const auto& shape=input.layout.shape;
    if(axis&&*axis>=shape.size())return detail::fail(ErrorCode::invalid_axis,"Reduction axis is outside the rank");
    Shape output_shape;if(!axis){if(keep_dims)output_shape.assign(shape.size(),1);}else{output_shape=shape;if(keep_dims)output_shape[*axis]=1;else output_shape.erase(output_shape.begin()+*axis);}
    auto output=Tensor::allocate(DType::f32,output_shape);if(!output)return std::unexpected(output.error());
    auto count=elements(output_shape);if(!count)return std::unexpected(count.error());auto source_count=elements(shape);if(!source_count)return std::unexpected(source_count.error());
    const auto width=axis?shape[*axis]:*source_count;if(!width&&*count&&op!=ReduceOp::sum)return detail::fail(ErrorCode::invalid_shape,"Non-sum reduction has an empty group");
    auto destination=output->view();for(std::size_t linear=0;linear<*count;++linear){auto out=index_from_linear(output_shape,linear);double sum=0, correction=0;float extremum=op==ReduceOp::maximum?-std::numeric_limits<float>::infinity():std::numeric_limits<float>::infinity();bool nan=false;
        for(std::size_t k=0;k<width;++k){Shape index;if(!axis)index=index_from_linear(shape,k);else if(keep_dims){index=out;index[*axis]=k;}else index=detail::axis_index(shape,*axis,out,k);
            auto value=read_f32(input,index);if(!value)return std::unexpected(value.error());nan=nan||std::isnan(*value);
            if(op==ReduceOp::sum||op==ReduceOp::mean){
                const double v=*value, next=sum+v;
                // Retain finite cancellation residuals, but never compensate infinities/NaNs.
                if(std::isfinite(sum)&&std::isfinite(v))
                    correction+=std::abs(sum)>=std::abs(v)?(sum-next)+v:(v-next)+sum;
                else correction=0;
                sum=next;
            }else if(op==ReduceOp::maximum)extremum=detail::ordered_max(extremum,*value);else extremum=detail::ordered_min(extremum,*value);}
        sum+=correction;
        const float value=nan?std::numeric_limits<float>::quiet_NaN():op==ReduceOp::sum?static_cast<float>(sum):op==ReduceOp::mean?static_cast<float>(sum/static_cast<double>(width)):extremum;
        auto result=write_f32(destination,out,value);if(!result)return std::unexpected(result.error());}
    return std::move(*output);
});}
}
