#include <cx/tensor/gguf_model_loader.hpp>
#include <cx/tensor/gguf_write.hpp>
#include "tensor_gguf_fixture.hpp"
#include <cstdio>

#include <cassert>
#include <cstdint>
#include <vector>
#include <utility>

using namespace cx::tensor;

int main() {
    const Shape shape{3, 2};
    auto tensor = Tensor::zeros(DType::f32, shape);
    assert(tensor);
    const std::vector<NamedTensorView> tensors{
        {"layer.weight", std::as_const(*tensor).view()}
    };
    auto image = write_gguf("test", tensors);
    assert(image);
    auto loader = GgufModelLoader::from_image(image->bytes());
    assert(loader);
    image->clear();

    auto descriptor = loader->tensor_descriptor("layer.weight");
    assert(descriptor);
    assert(descriptor->name == "layer.weight");
    assert((descriptor->dimensions == std::vector<std::uint64_t>{2, 3}));
    assert(descriptor->type == 0);
    const auto& original = loader->document().tensors.front();
    assert(descriptor->offset == original.offset);

    gguf::TensorInfo blocked; blocked.dimensions={32,2}; blocked.type=2;
    auto quantized=gguf::encoded_tensor_bytes(blocked);
    assert(quantized && *quantized==36);
    auto declaration = loader->tensor_declaration("layer.weight");
    assert(declaration);
    assert(declaration->descriptor.name == original.name);
    assert(declaration->descriptor.dimensions == original.dimensions);
    assert(declaration->descriptor.type == original.type);
    assert(declaration->descriptor.offset == original.offset);
    assert(declaration->encoded_bytes == 6 * sizeof(float));

    auto missing_descriptor = loader->tensor_descriptor("missing.weight");
    auto missing_declaration = loader->tensor_declaration("missing.weight");
    auto missing_parameter = loader->load_parameter("missing.weight");
    assert(!missing_descriptor && !missing_declaration && !missing_parameter);
    assert(missing_descriptor.error().code == ErrorCode::invalid_data);
    assert(missing_declaration.error().code == ErrorCode::invalid_data);
    assert(missing_parameter.error().code == ErrorCode::invalid_data);

    auto architecture = loader->architecture();
    assert(architecture && architecture->architecture == "test");
    auto parameter = loader->load_parameter("layer.weight");
    assert(parameter);
    assert(parameter->descriptor.dimensions == original.dimensions);
    // Native actual quantized image: Q4_0 block has 18 encoded bytes
    // but owns 32 decoded F32 elements (128 bytes). Offset is relative
    // to the data section, not absolute or the decoded byte count.
    tensor_test::GgufFixture fixture;fixture.header(1,0);
    fixture.directory("layer.quant",2,{32});fixture.pad(32);
    fixture.word(0x3c00,2); // F16 scale one
    for(int i=0;i<16;++i)fixture.word(0x97,1); // -1 in first half, +1 in second
    GgufModelLoaderOptions budgets;budgets.max_image_bytes=fixture.bytes.size();
    budgets.max_tensor_bytes=17;
    auto limited=GgufModelLoader::from_image(fixture.bytes,budgets);assert(limited);
    assert(limited->tensor_descriptor("layer.quant"));
    auto too_short=limited->tensor_declaration("layer.quant");
    assert(!too_short&&too_short.error().code==ErrorCode::bounds);
    budgets.max_tensor_bytes=18;
    auto exact=GgufModelLoader::from_image(fixture.bytes,budgets);assert(exact);
    auto quant_declaration=exact->tensor_declaration("layer.quant");
    assert(quant_declaration&&quant_declaration->encoded_bytes==18);
    assert(quant_declaration->descriptor.type==2&&quant_declaration->descriptor.offset==0);
    auto decoded_short=exact->load_parameter("layer.quant");
    assert(!decoded_short&&decoded_short.error().code==ErrorCode::allocation);
    budgets.max_tensor_bytes=128;
    auto full=GgufModelLoader::from_image(fixture.bytes,budgets);assert(full);
    auto quant=full->load_parameter("layer.quant");assert(quant);
    assert(quant->value.shape()==Shape{32}&&quant->value.dtype()==DType::f32);
    assert(quant->value.view().storage.size()==128);
    fixture.bytes.clear();
    full=std::unexpected(Error{ErrorCode::invalid_data,"released"});
    exact=std::unexpected(Error{ErrorCode::invalid_data,"released"});
    assert(quant_declaration->descriptor.name=="layer.quant");
    assert(quant_declaration->descriptor.dimensions==std::vector<std::uint64_t>{32});
    assert(quant_declaration->encoded_bytes==18);
    assert(*read_f32(quant->value.view(),Shape{0})==-1);
    assert(*read_f32(quant->value.view(),Shape{16})==1);
    std::puts("instrumentation: actual Q4_0 GGUF descriptor and encoded-byte budget independent from decoded owner; source and loader released");
    return 0;
}
