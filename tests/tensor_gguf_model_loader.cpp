#include <cx/tensor/gguf_model_loader.hpp>
#include <cx/tensor/gguf_write.hpp>
#include "tensor_gguf_fixture.hpp"

#include <cassert>
#include <cstdint>
#include <string>
#include <vector>
#include <optional>

using namespace cx::tensor;

static void vocabulary_and_tokenizer_owner() {
    tensor_test::GgufFixture fixture;fixture.header(0,6);
    auto array_strings=[&](std::string_view key,std::initializer_list<std::string_view> values){
        fixture.text(key);fixture.word(9,4);fixture.word(8,4);fixture.word(values.size(),8);
        for(auto value:values)fixture.text(value);
    };
    array_strings("tokenizer.ggml.tokens",{"a","b","ab","<unk>","<0xFF>","<s>","</s>"});
    array_strings("tokenizer.ggml.merges",{"a b"});
    fixture.text("tokenizer.ggml.token_type");fixture.word(9,4);fixture.word(5,4);fixture.word(7,8);
    for(unsigned t:{1,1,1,2,6,3,3})fixture.word(t,4);
    auto id=[&](std::string_view key,unsigned value){
        fixture.text(key);fixture.word(4,4);fixture.word(value,4);
    };
    id("tokenizer.ggml.unknown_token_id",3);
    id("tokenizer.ggml.bos_token_id",5);
    id("tokenizer.ggml.eos_token_id",6);
    fixture.pad(32);
    GgufModelLoaderOptions budget;budget.max_image_bytes=fixture.bytes.size();
    auto loader=GgufModelLoader::from_image(fixture.bytes,budget);assert(loader);
    auto vocabulary=loader->vocabulary();assert(vocabulary);
    auto tokenizer=loader->byte_bpe_tokenizer();assert(tokenizer);
    assert(vocabulary->size()==7 && vocabulary->id("ab")==2);
    assert(vocabulary->bos_id()==5 && vocabulary->eos_id()==6 && vocabulary->unknown_id()==3);
    assert(vocabulary->record(4)->type==6);
    gguf::VocabularyLimits short_vocab;short_vocab.max_tokens=6;
    assert(!loader->vocabulary(short_vocab));
    GgufBpeOptions short_token;short_token.limits.max_tokens=6;
    assert(!loader->byte_bpe_tokenizer(short_token));
    auto source=std::string("ab\xff!",4);
    auto encoded=tokenizer->encode(source);
    assert(encoded && (*encoded==std::vector<std::size_t>{2,4,3}));
    fixture.bytes.clear();
    loader=std::unexpected(Error{ErrorCode::invalid_data,"released"});
    assert(vocabulary->token(2)=="ab");
    auto decoded=tokenizer->decode(*encoded);
    assert(decoded && *decoded==std::string("ab\xff<unk>",8));
}
int main() {
    // Local owning model contract: build a tiny local GGUF image, inspect its
    // declared architecture and tensor descriptor, and load owned parameter
    // material using the public loader interface.
    const Shape shape{2};
    auto tensor = Tensor::zeros(DType::f32, shape);
    assert(tensor);
    assert(write_f32(tensor->view(),Shape{0},1.25f));
    assert(write_f32(tensor->view(),Shape{1},-3.5f));
    std::vector<NamedTensorView> tensors;
    tensors.push_back({"token_embd.weight", tensor.value().view()});

    GgufWriteOptions write_options;

    auto image = write_gguf("test", tensors, write_options);
    assert(image);

    GgufModelLoaderOptions loader_options;
    loader_options.max_image_bytes = image->size()-1;
    auto rejected=GgufModelLoader::from_image(image->bytes(),loader_options);
    assert(!rejected && rejected.error().code==ErrorCode::allocation);
    loader_options.max_image_bytes = image->size();
    loader_options.max_tensor_bytes = 7;
    auto limited=GgufModelLoader::from_image(image->bytes(),loader_options);
    assert(limited);
    assert(!limited->load_parameter("token_embd.weight"));
    assert(!limited->tensor_declaration("token_embd.weight"));
    loader_options.max_tensor_bytes=8;
    auto loader = GgufModelLoader::from_image(image.value().bytes(), loader_options);
    assert(loader);
    image->clear();
    assert(write_f32(tensor->view(),Shape{0},999));

    auto architecture = loader.value().architecture();
    assert(architecture);
    assert(architecture.value().architecture == "test");
    assert(architecture.value().tensors.size() == 1);
    assert(architecture.value().tensors.front().name == "token_embd.weight");

    auto declaration=loader->tensor_declaration("token_embd.weight");
    assert(declaration && declaration->encoded_bytes==8);
    auto parameter = loader.value().load_parameter("token_embd.weight");
    assert(parameter);
    assert(parameter.value().descriptor.dimensions == std::vector<std::uint64_t>{2});

    auto absent = loader.value().load_parameter("missing.weight");
    assert(!absent);
    // Instrument real owner separation: a second load is unaffected by
    // mutation of the first result; results also outlive the loader.
    assert(write_f32(parameter->value.view(),Shape{0},77));
    auto second=loader->load_parameter("token_embd.weight");assert(second);
    assert(*read_f32(second->value.view(),Shape{0})==1.25f);
    assert(*read_f32(second->value.view(),Shape{1})==-3.5f);
    std::optional<GgufModelParameter> detached;
    detached.emplace(std::move(*second));
    loader=std::unexpected(Error{ErrorCode::invalid_data,"released"});
    assert(detached->descriptor.name=="token_embd.weight");
    assert(*read_f32(detached->value.view(),Shape{0})==1.25f);
    assert(*read_f32(detached->value.view(),Shape{1})==-3.5f);
    vocabulary_and_tokenizer_owner();
    return 0;
}
