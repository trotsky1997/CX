#include "tensor_test.hpp"
#include <cx/tensor/join.hpp>
#include <array>
#include <cstring>
#include <cstdint>
using namespace cx::tensor;
int main(){auto a=tensor_test::make({2,1},{1,2}),b=tensor_test::make({2,2},{3,4,5,6});const std::array<TensorView,2> inputs{a.view(),b.view()};auto joined=concatenate(inputs,1);REQUIRE(joined);REQUIRE(joined->shape()==Shape({2,3}));REQUIRE(tensor_test::at(joined->view(),{0,1})==3);REQUIRE(tensor_test::at(joined->view(),{1,2})==6);
    auto x=tensor_test::make({}, {1}),y=tensor_test::make({}, {2});const std::array<TensorView,2> scalars{x.view(),y.view()};auto stacked=stack(scalars,0);REQUIRE(stacked);REQUIRE(stacked->shape()==Shape({2}));REQUIRE(tensor_test::at(stacked->view(),{1})==2);
    auto padded=pad(a.view(),std::array<std::size_t,2>{1,0},std::array<std::size_t,2>{0,1},-1);REQUIRE(padded);REQUIRE(padded->shape()==Shape({3,2}));REQUIRE(tensor_test::at(padded->view(),{0,0})==-1);REQUIRE(tensor_test::at(padded->view(),{1,0})==1);REQUIRE(tensor_test::at(padded->view(),{2,1})==-1);
    auto empty=Tensor::allocate(DType::f32,{0});REQUIRE(empty);auto only_padding=pad(empty->view(),Shape{1},Shape{1},7);REQUIRE(only_padding);REQUIRE(tensor_test::at(only_padding->view(),{1})==7);
    REQUIRE(!concatenate(inputs,0));REQUIRE(!stack(inputs,0));REQUIRE(!concatenate({},0));REQUIRE(!pad(a.view(),Shape{1},Shape{1},0));

    // Unit covers all eight physical dtype encodings: no conversion,
    // including signaling NaN payloads, signed zero and integer bytes.
    const std::array<DType,8> dtypes{DType::f32,DType::f64,DType::f16,DType::bf16,
                                    DType::i32,DType::i64,DType::i8,DType::u8};
    const std::array<std::byte,8> pattern{std::byte{0x01},std::byte{0x80},std::byte{0x81},std::byte{0x7f},
                                         std::byte{0x42},std::byte{0x00},std::byte{0xaa},std::byte{0x80}};
    unsigned byte_exact=0;
    for(auto dtype:dtypes) {
        auto width=element_size(dtype);
        auto scalar=Tensor::from_bytes(dtype,{},std::span(pattern).first(width),width);
        auto one=Tensor::from_bytes(dtype,{1},std::span(pattern).first(width),width);
        REQUIRE(scalar&&one);
        const std::array<TensorView,2> repeated_scalar{scalar->view(),scalar->view()};
        const std::array<TensorView,2> repeated_vector{one->view(),one->view()};
        auto both=stack(repeated_scalar,0,2*width);
        auto joined=concatenate(repeated_vector,0,2*width);
        REQUIRE(both&&joined&&both->dtype()==dtype&&joined->dtype()==dtype);
        REQUIRE(both->shape()==Shape({2})&&joined->shape()==Shape({2}));
        REQUIRE(both->view().storage.size()==2*width&&joined->view().storage.size()==2*width);
        for(auto output:{TensorView(both->view()),TensorView(joined->view())}) {
            REQUIRE(std::memcmp(output.storage.data(),pattern.data(),width)==0);
            REQUIRE(std::memcmp(output.storage.data()+width,pattern.data(),width)==0);
            ++byte_exact;
        }
    }
    auto int_scalar=Tensor::allocate(DType::i64,{},8);REQUIRE(int_scalar);
    const std::array<TensorView,2> mixed{x.view(),int_scalar->view()};
    auto rejected=stack(mixed,0);REQUIRE(!rejected&&rejected.error().code==ErrorCode::dtype);
    const std::array<TensorView,2> mixed_vectors{a.view(),TensorView{Layout{DType::i64,{1},{8},0},int_scalar->view().storage}};
    auto rejected_concat=concatenate(mixed_vectors,0);REQUIRE(!rejected_concat&&rejected_concat.error().code==ErrorCode::dtype);
    auto zero_i64=Tensor::allocate(DType::i64,{0,1},0);REQUIRE(zero_i64);
    const std::array<TensorView,2> empties{zero_i64->view(),zero_i64->view()};
    auto empty_join=concatenate(empties,1,0);auto empty_stack=stack(empties,0,0);
    REQUIRE(empty_join&&empty_join->shape()==Shape({0,2})&&empty_join->view().storage.empty());
    REQUIRE(empty_stack&&empty_stack->shape()==Shape({2,0,1})&&empty_stack->view().storage.empty());

    // Instrument actual I64 nonzero-offset borrowed IDs, concat followed by
    // transpose and stack. Mutation of all prior owners must not change
    // the independently owned 64-byte result.
    const std::int64_t large=INT64_C(9007199254740993), low=INT64_MIN;
    const std::array<std::int64_t,6> raw{101,large,102,103,low,104};
    auto owner=Tensor::from_bytes(DType::i64,{2,3},std::as_bytes(std::span(raw)));
    REQUIRE(owner);
    auto column=slice(owner->layout(),1,1,2);REQUIRE(column);
    TensorView borrowed{*column,owner->view().storage};
    const std::array<TensorView,2> columns{borrowed,borrowed};
    auto composed=concatenate(columns,1,32);REQUIRE(composed&&composed->shape()==Shape({2,2}));
    auto short_join=concatenate(columns,1,31);REQUIRE(!short_join&&short_join.error().code==ErrorCode::allocation);
    auto transposed=transpose(composed->layout(),std::array<std::size_t,2>{1,0});REQUIRE(transposed);
    const std::array<TensorView,2> matrices{
        TensorView{*transposed,composed->view().storage},TensorView{*transposed,composed->view().storage}};
    auto final=stack(matrices,1,64);REQUIRE(final&&final->shape()==Shape({2,2,2}));
    auto short_stack=stack(matrices,1,63);REQUIRE(!short_stack&&short_stack.error().code==ErrorCode::allocation);
    std::memset(owner->view().storage.data(),0,owner->view().storage.size());
    std::memset(composed->view().storage.data(),0,composed->view().storage.size());
    std::array<std::int64_t,8> result{};
    REQUIRE(final->view().storage.size()==sizeof(result));
    std::memcpy(result.data(),final->view().storage.data(),sizeof(result));
    REQUIRE(result==std::array<std::int64_t,8>{large,low,large,low,large,low,large,low});
    std::printf("typed_join byte_exact=%u offset=%zu composed_bytes=%zu final_bytes=%zu retained_ids=%zu\n",
                byte_exact,column->offset,composed->view().storage.size(),final->view().storage.size(),result.size());
}
