#include "cx/tensor/scatter_reduce.hpp"
#include <cassert>
#include <array>
#include <cmath>
#include <limits>

using namespace cx::tensor;
static Tensor make(Shape shape, std::initializer_list<float> values) {
    auto t=Tensor::allocate(DType::f32,std::move(shape)); assert(t);
    auto v=t->view(); std::size_t i=0; for(float x:values) assert(write_f32(v,index_from_linear(t->shape(),i++),x));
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
    Indices bad{{1},{3}}; auto bad_update=make({1},{1}); auto err=scatter_reduce(base.view(),bad,bad_update.view(),ScatterReduceOp::product); assert(!err);

    const float m=std::numeric_limits<float>::max();
    auto b=make({2},{42,99});
    auto u=make({5},{m,1,-m,m,m});
    Indices precise{{5},{0,0,0,1,1}};
    auto sum=scatter_reduce(b.view(),precise,u.view(),ScatterReduceOp::sum,false,8);
    auto mean=scatter_reduce(b.view(),precise,u.view(),ScatterReduceOp::mean,false,8);
    assert(sum && mean);
    assert(*read_f32(sum->view(),Shape{0})==1.0f);
    assert(std::isinf(*read_f32(sum->view(),Shape{1})));
    assert(*read_f32(mean->view(),Shape{0})==1.0f/3.0f);
    assert(*read_f32(mean->view(),Shape{1})==m);
    auto with=scatter_reduce(b.view(),precise,u.view(),ScatterReduceOp::mean,true);
    assert(with && *read_f32(with->view(),Shape{0})==43.0f/4.0f);
    assert(!scatter_reduce(b.view(),precise,u.view(),ScatterReduceOp::mean,false,7));
    auto nf=make({2},{std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity()});
    auto nan=scatter_reduce(b.view(),Indices{{2},{0,0}},nf.view(),ScatterReduceOp::sum,false);
    assert(nan && std::isnan(*read_f32(nan->view(),Shape{0})));
    assert(*read_f32(nan->view(),Shape{1})==0.0f);
    assert(write_f32(u.view(),Shape{0},0.0f));
    assert(*read_f32(mean->view(),Shape{1})==m);
}
