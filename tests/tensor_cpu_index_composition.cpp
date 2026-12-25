// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <vector>
#include <utility>
#ifdef CX_TENSOR_MODULE_SIDE
import cx.tensor;
#else
#include <cx/tensor.hpp>
#endif
using namespace cx::tensor;
namespace {
Tensor make(Shape shape,std::initializer_list<float> values) {
    auto t=Tensor::zeros(DType::f32,shape);assert(t);
    std::size_t i=0;
    for(float v:values)assert(write_f32(t->view(),index_from_linear(shape,i++),v));
    return std::move(*t);
}
void expect(const Tensor& t,Shape shape,std::initializer_list<float> values) {
    assert(t.shape()==shape&&t.dtype()==DType::f32);
    std::size_t i=0;
    for(float v:values)assert(*read_f32(t.view(),index_from_linear(shape,i++))==v);
}
}
int main(){
    auto image=make({1,1,2,4},{1,99,2,99,3,99,4,99});
    TensorView strided=image.view();strided.layout.shape[3]=2;strided.layout.strides[3]*=2;
    auto kernel=make({1,1,1,1},{2}),bias=make({1},{1});
    auto conv=conv2d(strided,kernel.view(),{},TensorView(bias.view()));assert(conv);
    expect(*conv,{1,1,2,2},{3,5,7,9});
    Pool2DOptions pool;pool.kernel={2,2};
    auto avg=average_pool2d(conv->view(),pool,AverageDivisor::valid_elements);
    auto max=max_pool2d(conv->view(),pool);assert(avg&&max);
    expect(*avg,{1,1,1,1},{6});expect(*max,{1,1,1,1},{9});
    auto flat=reshape(conv->layout(),{1,4});assert(flat);
    TensorView base{*flat,conv->view().storage};
    const std::array<std::int64_t,2> choose{3,1},destinations{1,1};
    auto sel=index_select(base,1,choose);assert(sel);expect(*sel,{1,2},{9,5});
    auto gathered=gather(base,1,Indices{{1,2},{2,0}});assert(gathered);
    expect(*gathered,{1,2},{7,3});
    auto invalid=gather(base,1,Indices{{1,1},{-1}});
    assert(!invalid&&invalid.error().code==ErrorCode::index);
    auto denied=scatter_add(base,1,destinations,gathered->view(),15);
    assert(!denied&&denied.error().code==ErrorCode::allocation);
    auto updated=scatter_add(base,1,destinations,gathered->view(),16);assert(updated);
    expect(*updated,{1,4},{3,15,7,9});
    auto eight=make({},{8}),fallback=make({}, {-1});
    auto mask=compare(CompareOp::gt,updated->view(),eight.view());assert(mask);
    assert(mask->dtype()==DType::u8);
    auto selected=where(mask->view(),updated->view(),fallback.view());
    assert(selected);expect(*selected,{1,4},{-1,15,-1,9});
    auto limited=where(mask->view(),updated->view(),fallback.view(),15);
    assert(!limited&&limited.error().code==ErrorCode::allocation);
    auto type_error=where(eight.view(),updated->view(),fallback.view());
    assert(!type_error&&type_error.error().code==ErrorCode::dtype);
    // The unbudgeted entry also retains generic matching dtype selection.
    auto bytes=where(mask->view(),mask->view(),mask->view());
    assert(bytes&&bytes->dtype()==DType::u8);
    assert(write_f32(image.view(),Shape{0,0,0,0},99));
    assert(write_f32(updated->view(),Shape{0,1},99));
    expect(*conv,{1,1,2,2},{3,5,7,9});
    expect(*selected,{1,4},{-1,15,-1,9});
    std::puts("instrumentation: real strided convolution/pool -> reshape/index/gather/repeated scatter -> broadcast comparison/where owner composition");
}
