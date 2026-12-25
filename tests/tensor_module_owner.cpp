// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <cassert>
#include <cstdio>
#include <utility>
#include <vector>
#ifdef CX_TENSOR_MODULE_SIDE
import cx.tensor;
#else
#include <cx/tensor.hpp>
#endif

int main(){
    using namespace cx::tensor;
    auto a=Tensor::zeros(DType::f32,{2,3});assert(a);
    for(std::size_t i=0;i<6;++i)
        assert(write_f32(a->view(),index_from_linear(a->shape(),i),static_cast<float>(i+1)));
    auto row=slice(a->layout(),1,1,3);assert(row&&row->offset==4);
    auto tr=transpose(*row,std::array<std::size_t,2>{1,0});assert(tr);
    TensorView borrowed{*tr,a->view().storage};
    auto denied=pack(borrowed,15);assert(!denied&&denied.error().code==ErrorCode::allocation);
    auto copy=pack(borrowed,16);assert(copy&&copy->shape()==(Shape{2,2}));
    assert(copy->layout().offset==0&&copy->layout().strides==std::vector<std::size_t>({8,4}));
    assert(*read_f32(copy->view(),Shape{0,0})==2);
    assert(*read_f32(copy->view(),Shape{0,1})==5);
    assert(*read_f32(copy->view(),Shape{1,0})==3);
    assert(*read_f32(copy->view(),Shape{1,1})==6);
    auto flat=reshape(copy->layout(),{4});assert(flat);
    TensorView f{*flat,copy->view().storage};
    assert(*read_f32(f,Shape{2})==3);
    assert(write_f32(a->view(),Shape{0,1},99));
    assert(*read_f32(f,Shape{0})==2);
    auto empty=Tensor::zeros(DType::f32,{0,3},0);assert(empty&&empty->view().storage.empty());
    auto wrong=read_f32(f,Shape{4});assert(!wrong&&wrong.error().code==ErrorCode::bounds);
#ifdef CX_TENSOR_MODULE_SIDE
    std::puts("instrumentation: actual cx.tensor import public Tensor slice/transpose/pack/reshape, owning clone, zero budget and bounds");
#else
    std::puts("instrumentation: actual cx/tensor.hpp public Tensor slice/transpose/pack/reshape, owning clone, zero budget and bounds");
#endif
}
