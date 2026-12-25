#include "tensor_test.hpp"
#include <cx/tensor/gguf.hpp>
#include <cx/tensor/gguf_write.hpp>
#include <cx/tensor/half.hpp>
#include <array>
#include <cstring>
#include <cx/tensor/gguf_model_loader.hpp>
#include <cstdint>
using namespace cx::tensor;
int main(){auto input=tensor_test::make({2,3},{1,2,3,4,5,6});auto layout=transpose(input.layout(),std::array<std::size_t,2>{1,0});REQUIRE(layout);GgufWriteOptions options;options.alignment=24;options.string_metadata.push_back({"general.name","fixture"});
    auto image=write_gguf("cx",{{"weight",{*layout,input.view().storage}}},options);REQUIRE(image);auto parsed=gguf::read(image->bytes());REQUIRE(parsed);REQUIRE(parsed->version==3);REQUIRE(parsed->alignment==24);auto tensor=gguf::load_tensor(*parsed,image->bytes(),"weight");REQUIRE(tensor);REQUIRE(tensor->shape()==Shape({3,2}));REQUIRE(tensor_test::at(tensor->view(),{2,1})==6);image->clear();REQUIRE(tensor_test::at(tensor->view(),{0,1})==4);
    const std::array<std::int32_t,2> integers{-1,123456};auto i32=Tensor::from_bytes(DType::i32,{2},std::as_bytes(std::span(integers)));REQUIRE(i32);auto written=write_gguf("cx",{{"integer",i32->view()}});REQUIRE(written);auto info=gguf::read(written->bytes());REQUIRE(info);REQUIRE(info->tensors[0].type==26);auto loaded=gguf::load_tensor(*info,written->bytes(),"integer");REQUIRE(loaded);std::int32_t first;std::memcpy(&first,loaded->view().storage.data(),4);REQUIRE(first==-1);
    auto half=convert_float(input.view(),DType::f16);REQUIRE(half);auto half_image=write_gguf("cx",{{"half",half->view()}});REQUIRE(half_image);auto half_info=gguf::read(half_image->bytes());REQUIRE(half_info);auto half_tensor=gguf::load_tensor(*half_info,half_image->bytes(),"half");REQUIRE(half_tensor);REQUIRE(half_tensor->dtype()==DType::f16);auto restored=convert_float(half_tensor->view(),DType::f32);REQUIRE(restored);REQUIRE(tensor_test::at(restored->view(),{1,2})==6);
    REQUIRE(!write_gguf("Invalid",{{"a",input.view()}}));REQUIRE(!write_gguf("cx",{{"a",input.view()},{"a",input.view()}}));auto small=options;small.max_output_bytes=24;REQUIRE(!write_gguf("cx",{{"a",input.view()}},small));
    auto unsigned_values=Tensor::allocate(DType::u8,{1});REQUIRE(unsigned_values);REQUIRE(!write_gguf("cx",{{"u8",unsigned_values->view()}}));auto bad=options;bad.string_metadata.push_back({"general.alignment","bad"});REQUIRE(!write_gguf("cx",{{"a",input.view()}},bad));
    auto empty=write_gguf("cx",{});REQUIRE(empty);REQUIRE(gguf::read(empty->bytes()));

    // Real writer -> reader -> owning loader with every represented ordinary dtype.
    auto bf=convert_float(input.view(),DType::bf16);REQUIRE(bf);
    const std::array<std::int8_t,2> i8bytes{-127,42};
    const std::array<std::int64_t,2> i64bytes{-9007199254740993LL,9007199254740995LL};
    const std::array<double,2> f64bytes{1.0/3.0,-1234.5};
    auto i8=Tensor::from_bytes(DType::i8,{2},std::as_bytes(std::span(i8bytes)));REQUIRE(i8);
    auto i64=Tensor::from_bytes(DType::i64,{2},std::as_bytes(std::span(i64bytes)));REQUIRE(i64);
    auto f64=Tensor::from_bytes(DType::f64,{2},std::as_bytes(std::span(f64bytes)));REQUIRE(f64);
    const std::vector<NamedTensorView> weights{{"f32",input.view()},{"f16",half->view()},
        {"bf16",bf->view()},{"i8",i8->view()},{"i32",i32->view()},{"i64",i64->view()},{"f64",f64->view()}};
    auto full=write_gguf("cx",weights,options);REQUIRE(full);
    auto exact=options;exact.max_output_bytes=full->size();
    auto bounded=write_gguf("cx",weights,exact);REQUIRE(bounded && bounded->size()==full->size());
    exact.max_output_bytes--;REQUIRE(!write_gguf("cx",weights,exact));
    auto directory=gguf::read(full->bytes());REQUIRE(directory && directory->tensors.size()==weights.size());
    const std::array<std::uint32_t,7> types{0,1,30,24,26,27,28};
    std::uint64_t previous_end=0;
    for(std::size_t k=0;k<types.size();++k){
        const auto& entry=directory->tensors[k];
        REQUIRE(entry.type==types[k] && entry.offset%24==0 && entry.offset>=previous_end);
        auto bytes=gguf::encoded_tensor_bytes(entry);REQUIRE(bytes);
        previous_end=entry.offset+*bytes;
    }
    auto owner=GgufModelLoader::from_image(full->bytes());REQUIRE(owner);
    full->clear();bounded->clear();
    for(const auto& item:weights){
        auto parameter=owner->load_parameter(item.name);REQUIRE(parameter);
        REQUIRE(parameter->value.dtype()==item.tensor.dtype());
        REQUIRE(parameter->value.shape()==item.tensor.shape());
        const auto actual=parameter->value.view().storage;
        REQUIRE(actual.size()==item.tensor.storage.size());
        REQUIRE(std::memcmp(actual.data(),item.tensor.storage.data(),actual.size())==0);
    }
}
