// SPDX-License-Identifier: Apache-2.0
#include "gguf_write.hpp"
#include "gguf_detail.hpp"
#include <cstring>
#include <limits>
#include <set>
namespace cx::tensor {
namespace {
struct WriteFailure{Error error;};
[[noreturn]] void write_fail(ErrorCode code,const char* text){throw WriteFailure{{code,text}};}
struct Output{
    std::vector<std::byte> bytes;std::size_t limit;
    void room(std::size_t count){if(count>limit||bytes.size()>limit-count)write_fail(ErrorCode::allocation,"GGUF output exceeds its byte budget");}
    void raw(cx::Bytes source){room(source.size());if(!source.empty())bytes.insert(bytes.end(),source.begin(),source.end());}
    void word(std::uint64_t value,unsigned width){room(width);for(unsigned i=0;i<width;++i)bytes.push_back(static_cast<std::byte>((value>>(i*8))&255));}
    void text(std::string_view value){word(value.size(),8);raw(std::as_bytes(std::span(value.data(),value.size())));}
    void align(std::size_t alignment){auto remainder=bytes.size()%alignment;auto count=remainder?alignment-remainder:0;room(count);bytes.resize(bytes.size()+count,std::byte{});}
};
std::uint32_t type(DType dtype){switch(dtype){case DType::f32:return 0;case DType::f16:return 1;case DType::bf16:return 30;case DType::i8:return 24;case DType::i32:return 26;case DType::i64:return 27;case DType::f64:return 28;default:write_fail(ErrorCode::dtype,"GGUF does not represent this CPU dtype");}}
}
Result<cx::Buffer> write_gguf(std::string_view architecture,const std::vector<NamedTensorView>& tensors,GgufWriteOptions options){return detail::guard([&]()->Result<cx::Buffer>{try{
    if(!gguf_detail::architecture(architecture)||!options.alignment||options.alignment%8||options.alignment>(1u<<20))return detail::fail(ErrorCode::invalid_data,"GGUF architecture or alignment is invalid");
    std::set<std::string> names,keys;std::vector<Tensor> packed;std::vector<std::size_t> offsets;std::vector<std::uint32_t> types;std::size_t data_size=0;
    for(const auto& tensor:tensors){if(!gguf_detail::tensor_name(tensor.name)||!names.insert(tensor.name).second)return detail::fail(ErrorCode::invalid_data,"GGUF tensor name is invalid or duplicated");const auto& shape=tensor.tensor.layout.shape;if(shape.empty()||shape.size()>4)return detail::fail(ErrorCode::invalid_shape,"GGUF writer supports tensor ranks one to four");for(auto dim:shape)if(!dim)return detail::fail(ErrorCode::invalid_shape,"GGUF tensor dimensions must be positive");types.push_back(type(tensor.tensor.layout.dtype));
        auto value=pack(tensor.tensor,options.max_output_bytes);if(!value)return std::unexpected(value.error());const auto size=value->view().storage.size();auto remainder=data_size%options.alignment,delta=remainder?options.alignment-remainder:0;
        if(delta>options.max_output_bytes||data_size>options.max_output_bytes-delta)return detail::fail(ErrorCode::allocation,"GGUF aligned tensor payload exceeds its budget");data_size+=delta;offsets.push_back(data_size);if(size>options.max_output_bytes||data_size>options.max_output_bytes-size)return detail::fail(ErrorCode::allocation,"GGUF tensor payload exceeds its budget");data_size+=size;packed.push_back(std::move(*value));}
    for(const auto& metadata:options.string_metadata)if(!gguf_detail::key(metadata.key)||!keys.insert(metadata.key).second||metadata.key=="general.architecture"||metadata.key=="general.alignment"||!gguf_detail::utf8(metadata.value))return detail::fail(ErrorCode::invalid_data,"GGUF metadata key or UTF-8 value is invalid");
    if(options.string_metadata.size()>std::numeric_limits<std::uint64_t>::max()-2)return detail::fail(ErrorCode::overflow,"GGUF metadata count overflows");Output output{{},options.max_output_bytes};
    output.raw(std::as_bytes(std::span("GGUF",std::size_t(4))));output.word(3,4);output.word(tensors.size(),8);output.word(options.string_metadata.size()+2,8);
    output.text("general.architecture");output.word(8,4);output.text(architecture);output.text("general.alignment");output.word(4,4);output.word(options.alignment,4);
    for(const auto& metadata:options.string_metadata){output.text(metadata.key);output.word(8,4);output.text(metadata.value);}
    for(std::size_t i=0;i<tensors.size();++i){const auto& shape=tensors[i].tensor.layout.shape;output.text(tensors[i].name);output.word(shape.size(),4);for(auto at=shape.rbegin();at!=shape.rend();++at)output.word(*at,8);output.word(types[i],4);output.word(offsets[i],8);}
    output.align(options.alignment);const auto data_begin=output.bytes.size();
    for(std::size_t i=0;i<packed.size();++i){output.align(options.alignment);if(output.bytes.size()-data_begin!=offsets[i])return detail::fail(ErrorCode::invalid_data,"GGUF payload offset assembly failed");auto view=packed[i].view();const auto width=element_size(view.layout.dtype);const auto count=view.storage.size()/width;
        for(std::size_t element=0;element<count;++element){std::uint64_t bits=0;switch(width){case 1:{std::uint8_t value;std::memcpy(&value,view.storage.data()+element,1);bits=value;break;}case 2:{std::uint16_t value;std::memcpy(&value,view.storage.data()+element*2,2);bits=value;break;}case 4:{std::uint32_t value;std::memcpy(&value,view.storage.data()+element*4,4);bits=value;break;}case 8:std::memcpy(&bits,view.storage.data()+element*8,8);break;}output.word(bits,static_cast<unsigned>(width));}}
    return cx::Buffer::copy(output.bytes);
}catch(const WriteFailure& failure){return std::unexpected(failure.error);}});}
}
