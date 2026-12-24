#include "tensor_test.hpp"
#include <cx/tensor/checkpoint.hpp>
#include <cx/tensor/optimizer.hpp>
#include <array>
#include <cstring>
using namespace cx::tensor;
const Tensor& named(const checkpoint::Checkpoint& value,std::string_view name){for(const auto& item:value.tensors)if(item.name==name)return item.tensor;REQUIRE(false);return value.tensors.front().tensor;}
int main(){auto matrix=tensor_test::make({2,3},{1,2,3,4,5,6}),scalar=tensor_test::make({}, {7});auto transpose_layout=transpose(matrix.layout(),std::array<std::size_t,2>{1,0});REQUIRE(transpose_layout);auto empty=Tensor::allocate(DType::f32,{2,0,3}),rank5=Tensor::allocate(DType::f32,{1,1,1,1,2});REQUIRE(empty);REQUIRE(rank5);REQUIRE(write_f32(rank5->view(),Shape{0,0,0,0,1},9));
    const std::array<std::uint8_t,3> byte_values{0,128,255};auto bytes=Tensor::from_bytes(DType::u8,{3},std::as_bytes(std::span(byte_values)));REQUIRE(bytes);const std::array<double,1> negative_zero{-0.0};auto double_scalar=Tensor::from_bytes(DType::f64,{},std::as_bytes(std::span(negative_zero)));REQUIRE(double_scalar);
    const std::vector<NamedTensorView> views{{"matrix",{*transpose_layout,matrix.view().storage}},{"scalar",scalar.view()},{"empty",empty->view()},{"rank5",rank5->view()},{"bytes",bytes->view()},{"double",double_scalar->view()}};
    auto image=checkpoint::save("17",views);REQUIRE(image);auto restored=checkpoint::load(image->bytes());REQUIRE(restored);REQUIRE(restored->step=="17");REQUIRE(restored->tensors.size()==6);image->clear();
    REQUIRE(named(*restored,"matrix").shape()==Shape({3,2}));REQUIRE(tensor_test::at(named(*restored,"matrix").view(),{2,1})==6);REQUIRE(named(*restored,"scalar").shape().empty());REQUIRE(tensor_test::at(named(*restored,"scalar").view(),{})==7);
    REQUIRE(named(*restored,"empty").shape()==Shape({2,0,3}));REQUIRE(named(*restored,"empty").view().storage.empty());REQUIRE(named(*restored,"rank5").shape()==Shape({1,1,1,1,2}));REQUIRE(tensor_test::at(named(*restored,"rank5").view(),{0,0,0,0,1})==9);
    const auto& loaded_bytes=named(*restored,"bytes");REQUIRE(loaded_bytes.dtype()==DType::u8);REQUIRE(std::to_integer<unsigned>(loaded_bytes.view().storage[1])==128);REQUIRE(std::to_integer<unsigned>(loaded_bytes.view().storage[2])==255);double zero;std::memcpy(&zero,named(*restored,"double").view().storage.data(),8);REQUIRE(std::signbit(zero));
    REQUIRE(!checkpoint::save("",views));REQUIRE(!checkpoint::save("1",std::vector<NamedTensorView>{{"same",matrix.view()},{"same",matrix.view()}}));GgufWriteOptions reserved;reserved.string_metadata.push_back({"cx.checkpoint.step","bad"});REQUIRE(!checkpoint::save("1",views,reserved));
    auto second=checkpoint::save("18",views);REQUIRE(second);checkpoint::LoadLimits tiny;tiny.max_total_tensor_bytes=1;auto limited=checkpoint::load(second->bytes(),tiny);REQUIRE(!limited);REQUIRE(limited.error().code==checkpoint::Error::Code::limit_exceeded);
    auto no_tensors=checkpoint::save("0",std::span<const NamedTensorView>{});REQUIRE(no_tensors);checkpoint::LoadLimits none;none.max_entries=0;none.max_total_tensor_bytes=0;auto blank=checkpoint::load(no_tensors->bytes(),none);REQUIRE(blank);REQUIRE(blank->tensors.empty());
    GgufWriteOptions missing_step;missing_step.string_metadata.push_back({std::string(checkpoint::format_metadata_key),std::string(checkpoint::format_version)});auto foreign=write_gguf(checkpoint::architecture,{},missing_step);REQUIRE(foreign);auto missing=checkpoint::load(foreign->bytes());REQUIRE(!missing);REQUIRE(missing.error().code==checkpoint::Error::Code::missing_step);

    // Parameters and Adam moments restore into a live optimizer continuation.
    auto parameter=tensor_test::make({1},{1}),gradient=tensor_test::make({1},{1});auto adam=AdamW::create(parameter.view(),0.1f,0,0,1e-8f,0.1f);REQUIRE(adam);auto updated=adam->step(parameter.view(),gradient.view());REQUIRE(updated);
    auto training=checkpoint::save("1",std::vector<NamedTensorView>{{"parameters",updated->view()},{"adam.first",adam->first_moment()},{"adam.second",adam->second_moment()}});REQUIRE(training);auto state=checkpoint::load(training->bytes());REQUIRE(state);REQUIRE(state->step=="1");
    auto resumed=AdamW::from_state(std::move(state->tensors[1].tensor),std::move(state->tensors[2].tensor),1,0.1f,0,0,1e-8f,0.1f);REQUIRE(resumed);auto continued=adam->step(updated->view(),gradient.view()),restored_step=resumed->step(state->tensors[0].tensor.view(),gradient.view());REQUIRE(continued);REQUIRE(restored_step);REQUIRE(resumed->step_count()==2);REQUIRE(tensor_test::near(tensor_test::at(continued->view(),{0}),tensor_test::at(restored_step->view(),{0})));
}
