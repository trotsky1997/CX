#include "tensor_test.hpp"
#include <array>
#include <limits>
using namespace cx::tensor;
int main(){auto layout=contiguous_layout(DType::f32,{2,3});REQUIRE(layout);REQUIRE(layout->strides==Shape({12,4}));auto bytes=required_bytes(*layout);REQUIRE(bytes&&*bytes==24);REQUIRE(is_contiguous(*layout));
    auto scalar=contiguous_layout(DType::i64,{});REQUIRE(scalar);REQUIRE(*elements({})==1);REQUIRE(*required_bytes(*scalar)==8);
    auto empty=contiguous_layout(DType::f32,{4,0,3});REQUIRE(empty);REQUIRE(*elements(empty->shape)==0);REQUIRE(*required_bytes(*empty)==0);
    REQUIRE(!elements({std::numeric_limits<std::size_t>::max(),2}));REQUIRE(!contiguous_layout(DType::u8,Shape(9,1)));
    auto selected=slice(*layout,1,0,3,2);REQUIRE(selected);REQUIRE(selected->shape==Shape({2,2}));REQUIRE(selected->strides==Shape({12,8}));
    auto transposed=transpose(*layout,std::array<std::size_t,2>{1,0});REQUIRE(transposed);REQUIRE(transposed->shape==Shape({3,2}));REQUIRE(transposed->strides==Shape({4,12}));
    auto at=locate(*layout,std::array<std::size_t,2>{1,2},24);REQUIRE(at&&*at==20);REQUIRE(!locate(*layout,std::array<std::size_t,2>{2,0},24));
    auto reshaped=reshape(*layout,{3,2});REQUIRE(reshaped);REQUIRE(reshaped->strides==Shape({8,4}));REQUIRE(!reshape(*transposed,{6}));
    // A contiguous sub-layout retains its nonzero offset on reshape.
    Layout offset_layout{DType::f32, {2}, {4}, 8};
    auto offset_shape = reshape(offset_layout, {1, 2});
    REQUIRE(offset_shape && offset_shape->offset == 8);
    auto offset_extent = required_bytes(*offset_shape);
    REQUIRE(offset_extent && *offset_extent == 16);
    auto last = locate(*offset_shape, std::array<std::size_t, 2>{0, 1}, 16);
    REQUIRE(last && *last == 12);
    // Contiguous strides alone are insufficient: offset plus reachable
    // bytes must be representable before publishing another layout.
    Layout overflowing{DType::u8, {2}, {1}, std::numeric_limits<std::size_t>::max() - 1};
    REQUIRE(is_contiguous(overflowing));
    auto bad_extent = required_bytes(overflowing);
    REQUIRE(!bad_extent && bad_extent.error().code == ErrorCode::overflow);
    auto bad_reshape = reshape(overflowing, {1, 2});
    REQUIRE(!bad_reshape && bad_reshape.error().code == ErrorCode::overflow);
    auto broadcast=broadcast_shape({0,1,4},{1,3,4});REQUIRE(broadcast);REQUIRE(*broadcast==Shape({0,3,4}));REQUIRE(!broadcast_shape({2},{3}));
    REQUIRE(broadcast_index(std::array<std::size_t,3>{5,2,7},{1,3})==Shape({0,7}));REQUIRE(index_from_linear({2,3},5)==Shape({1,2}));
    Layout bad{DType::f32,{2},{},0};REQUIRE(!required_bytes(bad));REQUIRE(!locate(bad,std::array<std::size_t,1>{0},8));
    REQUIRE(!slice(*layout,2,0,1));REQUIRE(!slice(*layout,1,0,3,0));REQUIRE(!transpose(*layout,std::array<std::size_t,2>{0,0}));

    // An empty endpoint of a nonzero-offset strided subview must not
    // manufacture an address past the parent's reachable storage.
    auto tail=slice(*layout,1,1,3);REQUIRE(tail&&tail->offset==4);
    auto no_rows=slice(*tail,0,2,2);REQUIRE(no_rows&&no_rows->shape==Shape({0,2}));
    REQUIRE(no_rows->offset==4&&*required_bytes(*no_rows)==4);
    auto empty_other=slice(*empty,0,3,4);REQUIRE(empty_other&&empty_other->offset==0);
    REQUIRE(empty_other->shape==Shape({1,0,3})&&*required_bytes(*empty_other)==0);
    auto stepped_empty=slice(*tail,0,2,2,2);REQUIRE(stepped_empty&&stepped_empty->strides[0]==24);
    auto empty_read=locate(*no_rows,std::array<std::size_t,2>{0,0},24);REQUIRE(!empty_read&&empty_read.error().code==ErrorCode::bounds);
}
