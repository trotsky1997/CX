// SPDX-License-Identifier: Apache-2.0
#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <cx/tensor/tensor_masked_sequence_loss.hpp>
#include <array>
#include <cmath>
#include <limits>
using namespace cx::tensor;
template<class T> T take(Result<T> r) { REQUIRE(r); return std::move(*r); }
void check(TensorView v,const Shape& shape,std::initializer_list<float> values) {
    REQUIRE(v.dtype()==DType::f32 && v.shape()==shape && elements(shape).value()==values.size());
    std::size_t i=0;
    for(auto e:values) REQUIRE(std::abs(take(read_f32(v,index_from_linear(shape,i++)))-e)<1e-6f);
}
int main() {
    Graph g;
    auto logits=take(g.input(DType::f32,{2,2,2}));
    auto score=take(g.input(DType::f32,{2,2}));
    auto explicit_mask=take(g.input(DType::u8,{2,2}));
    auto wrong_mask=take(g.input(DType::u8,{4}));
    auto threshold=take(g.constant(tensor_test::make({}, {0})));
    auto mask=take(g.operation(GraphOp::gt,std::array{score,threshold}));
    GraphParameters p;p.sequence_labels={0,999,1,99};p.ignored_class_id=99;
    const auto before=g.nodes().size();
    REQUIRE(!g.operation(GraphOp::masked_sequence_cross_entropy,std::array{logits},p));
    REQUIRE(!g.operation(GraphOp::masked_sequence_cross_entropy,std::array{logits,score},p));
    REQUIRE(!g.operation(GraphOp::masked_sequence_cross_entropy,std::array{logits,wrong_mask},p));
    REQUIRE(!g.operation(GraphOp::masked_sequence_cross_entropy,std::array{score,mask},p));
    auto invalid=p;invalid.sequence_labels.pop_back();
    REQUIRE(!g.operation(GraphOp::masked_sequence_cross_entropy,std::array{logits,mask},invalid));
    REQUIRE(g.nodes().size()==before);
    auto loss=take(g.operation(GraphOp::masked_sequence_cross_entropy,std::array{logits,mask},p));
    auto explicit_loss=take(g.operation(GraphOp::masked_sequence_cross_entropy,std::array{logits,explicit_mask},p));
    p.class_empty_zero=true;
    auto zero=take(g.operation(GraphOp::masked_sequence_cross_entropy,std::array{logits,mask},p));
    auto lv=tensor_test::make({2,2,2},{0,0,0,0,0,0,0,0});
    auto sv=tensor_test::make({2,2},{1,-1,2,3});
    auto mv=take(Tensor::allocate(DType::u8,{2,2}));
    mv.view().storage[0]=std::byte{1};mv.view().storage[2]=std::byte{1};mv.view().storage[3]=std::byte{1};
    auto wv=take(Tensor::allocate(DType::u8,{4}));
    const std::array b{InputBinding{logits,lv.view()},InputBinding{score,sv.view()},
        InputBinding{explicit_mask,mv.view()},InputBinding{wrong_mask,wv.view()}};
    auto r=take(g.execute(b,std::array{loss,explicit_loss}));
    check(r[0].view(),{},{std::log(2.f)});
    check(r[1].view(),{},{std::log(2.f)});
    auto seed=tensor_test::make({}, {2});
    auto vg=take(differentiate_seeded(g,b,loss,seed.view(),std::array{logits,score}));
    check(vg[0].view(),{2,2,2},{-.5,.5,0,0,.5,-.5,0,0});
    check(vg[1].view(),{2,2},{0,0,0,0});
    auto mg=differentiate_seeded(g,b,loss,seed.view(),std::array{mask});
    REQUIRE(!mg && mg.error().code==ErrorCode::dtype);
    auto infseed=tensor_test::make({}, {std::numeric_limits<float>::infinity()});
    auto iv=take(differentiate_seeded(g,b,loss,infseed.view(),std::array{logits}));
    for(auto k:{2u,3u,6u,7u})
        REQUIRE(take(read_f32(iv[0].view(),index_from_linear({2,2,2},k)))==0);
    mv.view().storage[1]=std::byte{2};
    auto badmask=g.execute(b,std::array{explicit_loss});
    REQUIRE(!badmask && badmask.error().code==ErrorCode::invalid_data);
    mv.view().storage[1]=std::byte{1};
    auto badlabel=g.execute(b,std::array{explicit_loss});
    REQUIRE(!badlabel && badlabel.error().code==ErrorCode::index);
    mv.view().storage[1]=std::byte{0};
    REQUIRE(write_f32(lv.view(),Shape{0,1,0},std::numeric_limits<float>::infinity()));
    auto badlogits=g.execute(b,std::array{loss});
    REQUIRE(!badlogits && badlogits.error().code==ErrorCode::invalid_data);
    REQUIRE(write_f32(lv.view(),Shape{0,1,0},0));
    for(std::size_t k=0;k<4;++k) REQUIRE(write_f32(sv.view(),index_from_linear({2,2},k),0));
    auto strict=g.execute(b,std::array{loss});
    REQUIRE(!strict && strict.error().code==ErrorCode::invalid_shape);
    auto z=take(g.execute(b,std::array{zero}));
    check(z[0].view(),{},{0});
    auto zg=take(differentiate_seeded(g,b,zero,infseed.view(),std::array{logits}));
    check(zg[0].view(),{2,2,2},{0,0,0,0,0,0,0,0});
    auto layout=take(transpose(mv.layout(),Shape{1,0}));
    auto strided=take(sequence_mask_values(TensorView{layout,mv.view().storage},{2,2}));
    REQUIRE(strided==std::vector<std::uint8_t>({1,1,0,1}));
    auto too_short=sequence_mask_values(TensorView{layout,mv.view().storage.first(1)},{2,2});
    REQUIRE(!too_short && too_short.error().code==ErrorCode::bounds);
    Graph empty;
    auto el=take(empty.input(DType::f32,{2,0,2}));
    auto em=take(empty.input(DType::u8,{2,0}));
    GraphParameters ep;ep.class_empty_zero=true;
    auto er=take(empty.operation(GraphOp::masked_sequence_cross_entropy,std::array{el,em},ep));
    auto elv=take(Tensor::allocate(DType::f32,{2,0,2}));
    auto emv=take(Tensor::allocate(DType::u8,{2,0}));
    const std::array eb{InputBinding{el,elv.view()},InputBinding{em,emv.view()}};
    auto eo=take(empty.execute(eb,std::array{er}));
    check(eo[0].view(),{},{0});
    auto eg=take(differentiate_seeded(empty,eb,er,seed.view(),std::array{el}));
    check(eg[0].view(),{2,0,2},{});

}
