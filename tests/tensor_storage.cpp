#include "tensor_test.hpp"
#include <array>
#include <cstring>
#include <cstdint>
#include <limits>
#include <cstdio>
#include <algorithm>
using namespace cx::tensor;
static void integer_owner_layout_probe() {
    constexpr std::int64_t large=9007199254740993LL;
    constexpr std::int64_t minimum=std::numeric_limits<std::int64_t>::min();
    auto retained=[&] {
        std::array<std::int64_t,4> source{17,large,-123,minimum};
        auto owner=Tensor::from_bytes(DType::i64,{4},std::as_bytes(std::span(source)),32);
        REQUIRE(owner && owner->dtype()==DType::i64);
        source.fill(0); // input no longer supplies the owned storage
        Layout alias{DType::i64,{2,2},{0,16},8};
        REQUIRE(required_bytes(alias) && *required_bytes(alias)==32);
        auto transposed=transpose(alias,std::array<std::size_t,2>{1,0});
        REQUIRE(transposed && !is_contiguous(*transposed));
        REQUIRE(locate(*transposed,Shape{0,0},32).value()==8);
        REQUIRE(locate(*transposed,Shape{0,1},32).value()==8);
        REQUIRE(locate(*transposed,Shape{1,0},32).value()==24);
        auto output=pack({*transposed,owner->view().storage},32);
        REQUIRE(output && output->dtype()==DType::i64 &&
                output->shape()==Shape({2,2}) && output->layout().offset==0);
        auto short_budget=pack({*transposed,owner->view().storage},31);
        REQUIRE(!short_budget && short_budget.error().code==ErrorCode::allocation);
        auto short_backing=pack({*transposed,owner->view().storage.first(31)},32);
        REQUIRE(!short_backing && short_backing.error().code==ErrorCode::bounds);
        std::fill(owner->view().storage.begin(),owner->view().storage.end(),std::byte{0});
        return std::move(*output);
    }();
    // The source owner is gone and the aliased rows are now independent
    // byte-preserving contiguous elements. No floating conversion is used.
    std::array<std::int64_t,4> actual{};
    std::memcpy(actual.data(),retained.view().storage.data(),32);
    REQUIRE(actual==std::array<std::int64_t,4>{large,large,minimum,minimum});
    auto flat=reshape(retained.layout(),{4});
    REQUIRE(flat && flat->dtype==DType::i64);
    auto repacked=pack({*flat,retained.view().storage},32);
    REQUIRE(repacked && repacked->shape()==Shape({4}));
    auto clone=repacked->clone();
    REQUIRE(clone);
    std::fill(repacked->view().storage.begin(),repacked->view().storage.end(),std::byte{0});
    std::array<std::int64_t,4> final{};
    std::memcpy(final.data(),clone->view().storage.data(),32);
    REQUIRE(final==actual);
    auto wrong_read=read_f32(clone->view(),Shape{0});
    REQUIRE(!wrong_read && wrong_read.error().code==ErrorCode::dtype);
    std::printf("TRACE tensor_i64 alias_offsets=8,8,24,24 packed_bytes=%zu exact=%lld,%lld,%lld,%lld short_budget=allocation short_storage=bounds owning=1\n",
                clone->view().storage.size(),(long long)final[0],(long long)final[1],(long long)final[2],(long long)final[3]);
}
int main(){integer_owner_layout_probe();std::array<float,4> source{1,2,3,4};auto tensor=Tensor::from_bytes(DType::f32,{2,2},std::as_bytes(std::span(source)));REQUIRE(tensor);source[0]=99;REQUIRE(tensor_test::at(tensor->view(),{0,0})==1);
    auto copy=tensor->clone();REQUIRE(copy);REQUIRE(write_f32(copy->view(),Shape{0,0},7));REQUIRE(tensor_test::at(tensor->view(),{0,0})==1);
    auto borrowed=tensor->view();Tensor moved=std::move(*tensor);REQUIRE(tensor_test::at(borrowed,{1,1})==4);REQUIRE(moved.shape()==Shape({2,2}));
    auto layout=transpose(moved.layout(),std::array<std::size_t,2>{1,0});REQUIRE(layout);auto packed=pack({*layout,moved.view().storage});REQUIRE(packed);REQUIRE(tensor_test::at(packed->view(),{0,1})==3);REQUIRE(tensor_test::at(packed->view(),{1,0})==2);
    auto empty=Tensor::allocate(DType::f32,{0,3});REQUIRE(empty);REQUIRE(empty->view().storage.empty());REQUIRE(!Tensor::allocate(DType::f32,{10},4));
    REQUIRE(!Tensor::from_bytes(DType::f32,{2},std::as_bytes(std::span(source))));
    TensorView truncated{moved.layout(),moved.view().storage.first(4)};REQUIRE(!pack(truncated));REQUIRE(!read_f32(truncated,Shape{1,1}));
    // A nonzero source offset must survive packing; the destination has
    // its own contiguous storage and is budgeted by logical output size.
    auto row = slice(moved.layout(), 0, 1, 2);
    REQUIRE(row && row->offset == 2 * sizeof(float));
    TensorView row_view{*row, moved.view().storage};
    auto row_copy = pack(row_view, 2 * sizeof(float));
    REQUIRE(row_copy && row_copy->layout().offset == 0);
    REQUIRE(tensor_test::at(row_copy->view(), {0, 0}) == 3);
    REQUIRE(tensor_test::at(row_copy->view(), {0, 1}) == 4);
    auto short_budget = pack(row_view, 2 * sizeof(float) - 1);
    REQUIRE(!short_budget && short_budget.error().code == ErrorCode::allocation);
    REQUIRE(write_f32(moved.view(), Shape{1, 0}, 9));
    REQUIRE(tensor_test::at(row_copy->view(), {0, 0}) == 3);
    TensorView short_source{*row, moved.view().storage.first(4 * sizeof(float) - 1)};
    auto rejected = pack(short_source);
    REQUIRE(!rejected && rejected.error().code == ErrorCode::bounds);
    auto integer=Tensor::allocate(DType::i32,{1});REQUIRE(integer);REQUIRE(!read_f32(integer->view(),Shape{0}));REQUIRE(!write_f32(integer->view(),Shape{0},1));

    // Actual nonzero-offset view -> empty slice -> pack and reshape.
    // Packing a legitimate empty slice consumes zero byte budget and never
    // reads the artificial past-end location; the source remains unchanged.
    auto column=slice(moved.layout(),1,1,2);REQUIRE(column&&column->offset==4);
    auto end=slice(*column,0,2,2);REQUIRE(end&&end->offset==4);
    auto packed_empty=pack({*end,moved.view().storage},0);
    REQUIRE(packed_empty&&packed_empty->shape()==Shape({0,1})&&packed_empty->view().storage.empty());
    auto reshaped_empty=reshape(packed_empty->layout(),{0,2});
    REQUIRE(reshaped_empty);
    auto repacked=pack({*reshaped_empty,packed_empty->view().storage},0);
    REQUIRE(repacked&&repacked->view().storage.empty());
    REQUIRE(tensor_test::at(moved.view(),{0,1})==2&&tensor_test::at(moved.view(),{1,1})==4);
    auto prior_empty=Tensor::allocate(DType::f32,{0,3},0);REQUIRE(prior_empty);
    auto empty_columns=slice(prior_empty->layout(),1,1,3);REQUIRE(empty_columns);
    auto packed_columns=pack({*empty_columns,prior_empty->view().storage},0);
    REQUIRE(packed_columns&&packed_columns->shape()==Shape({0,2})&&packed_columns->view().storage.empty());
    // Malformed manually supplied offsets are still rejected before packing.
    auto forged=*end;forged.offset=moved.view().storage.size()+1;
    auto rejected_empty=pack({forged,moved.view().storage},0);
    REQUIRE(!rejected_empty&&rejected_empty.error().code==ErrorCode::bounds);
    std::puts("instrumentation: empty strided slice and existing empty input packed/reshaped under zero byte budget; original bytes retained");
}
