#include "cx/tensor/scatter_reduce.hpp"
#include <cassert>
#include <array>
#include <cmath>

using namespace cx::tensor;
static Tensor make(Shape shape, std::initializer_list<float> values) {
    auto t=Tensor::allocate(DType::f32,std::move(shape)); assert(t);
    auto v=t->view(); std::size_t i=0; for(float x:values) assert(detail::linear(v,i++,x));
    return std::move(*t);
}
int main() {
    auto base=make({3},{10,20,30}); auto updates=make({4},{5,7,2,9});
    Indices ix{{4},{1,1,2,1}};
    auto r=scatter_reduce(base.view(),ix,updates.view(),ScatterReduceOp::minimum,true); assert(r);
    assert(read_f32(r->view(),std::array<std::size_t,1>{1}).value()==5);
    assert(read_f32(r->view(),std::array<std::size_t,1>{2}).value()==2);
    auto assigned=scatter_reduce(base.view(),ix,updates.view(),ScatterReduceOp::assign,false); assert(assigned);
    assert(read_f32(assigned->view(),std::array<std::size_t,1>{1}).value()==9);
    assert(read_f32(assigned->view(),std::array<std::size_t,1>{0}).value()==0);
    Indices axis_ix{{2},{0,0}}; auto axis_updates=make({2,2},{2,3,4,5}); auto axis_base=make({2,3},{10,11,12,20,21,22});
    auto axis_result=scatter_reduce(axis_base.view(),1,axis_ix,axis_updates.view(),ScatterReduceOp::maximum,true); assert(axis_result);
    assert(read_f32(axis_result->view(),std::array<std::size_t,2>{0,0}).value()==10);
    assert(read_f32(axis_result->view(),std::array<std::size_t,2>{1,0}).value()==20);
    Indices bad{{1},{3}}; auto err=scatter_reduce(base.view(),bad,make({1},{1}).view(),ScatterReduceOp::product); assert(!err);
}
