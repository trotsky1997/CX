// SPDX-License-Identifier: Apache-2.0
#include "checkpoint.hpp"
#include "cpu_detail.hpp"
#include "gguf_detail.hpp"
#include <algorithm>
#include <charconv>
#include <map>
#include <new>
#include <set>
#include <stdexcept>
namespace cx::tensor::checkpoint {
namespace {
auto failure(Error::Code code,std::string message){return std::unexpected(Error{code,std::move(message)});}
template<class F> auto guarded(F&& action)->decltype(action()){try{return action();}catch(const std::bad_alloc&){return failure(Error::Code::limit_exceeded,"Checkpoint allocation failed");}catch(const std::length_error&){return failure(Error::Code::limit_exceeded,"Checkpoint container limit exceeded");}}
std::string_view dtype_name(DType type){switch(type){case DType::f32:return "f32";case DType::f64:return "f64";case DType::f16:return "f16";case DType::bf16:return "bf16";case DType::i32:return "i32";case DType::i64:return "i64";case DType::i8:return "i8";case DType::u8:return "u8";}return {};}
Result<DType> dtype_value(std::string_view text){for(auto type:{DType::f32,DType::f64,DType::f16,DType::bf16,DType::i32,DType::i64,DType::i8,DType::u8})if(dtype_name(type)==text)return type;return failure(Error::Code::invalid_format,"Checkpoint dtype is unknown");}
std::uint32_t physical_type(DType type){switch(type){case DType::f32:return 0;case DType::f64:return 28;case DType::f16:return 1;case DType::bf16:return 30;case DType::i32:return 26;case DType::i64:return 27;case DType::i8:case DType::u8:return 24;}return 0;}
std::string prefix(std::size_t index){return "cx.checkpoint.tensor_"+std::to_string(index)+".";}
std::string encode_shape(const Shape& shape){std::string result="[";for(std::size_t i=0;i<shape.size();++i){if(i)result+=',';result+=std::to_string(shape[i]);}return result+"]";}
Result<Shape> decode_shape(std::string_view text){if(text.size()<2||text.front()!='['||text.back()!=']')return failure(Error::Code::invalid_format,"Checkpoint logical shape has invalid syntax");text.remove_prefix(1);text.remove_suffix(1);Shape result;if(text.empty())return result;
    for(;;){if(result.size()>=max_rank)return failure(Error::Code::invalid_format,"Checkpoint logical shape exceeds maximum rank");const auto comma=text.find(',');const auto token=text.substr(0,comma);std::size_t value=0;auto [last,error]=std::from_chars(token.data(),token.data()+token.size(),value);if(token.empty()||error!=std::errc{}||last!=token.data()+token.size())return failure(Error::Code::invalid_format,"Checkpoint logical extent is invalid");result.push_back(value);if(comma==std::string_view::npos)break;text.remove_prefix(comma+1);if(text.empty())return failure(Error::Code::invalid_format,"Checkpoint logical shape ends with a comma");}return result;}
}
Result<cx::Buffer> save(std::string_view step,std::span<const NamedTensorView> tensors,GgufWriteOptions options){return guarded([&]()->Result<cx::Buffer>{
    if(step.empty()||step.size()>gguf::Limits{}.max_string_bytes||!gguf_detail::utf8(step))return failure(Error::Code::invalid_argument,"Checkpoint step must be a nonempty bounded UTF-8 string");
    for(const auto& metadata:options.string_metadata)if(metadata.key.starts_with("cx.checkpoint."))return failure(Error::Code::invalid_argument,"Checkpoint-owned metadata keys cannot be supplied as custom metadata");
    std::set<std::string> names;std::vector<Tensor> owners;std::vector<NamedTensorView> views;owners.reserve(tensors.size());views.reserve(tensors.size());
    options.string_metadata.push_back({std::string(format_metadata_key),std::string(format_version)});options.string_metadata.push_back({std::string(step_metadata_key),std::string(step)});
    for(std::size_t i=0;i<tensors.size();++i){const auto& item=tensors[i];if(!gguf_detail::tensor_name(item.name))return failure(Error::Code::invalid_argument,"Checkpoint tensor name is invalid");if(!names.insert(item.name).second)return failure(Error::Code::duplicate_name,"Duplicate checkpoint tensor name: "+item.name);if(auto status=detail::view_status(item.tensor);!status)return failure(Error::Code::invalid_argument,status.error().message);
        const auto dtype=item.tensor.layout.dtype;auto logical=contiguous_layout(dtype,item.tensor.layout.shape);if(!logical)return failure(Error::Code::invalid_argument,logical.error().message);auto count=elements(item.tensor.layout.shape);if(!count)return failure(Error::Code::invalid_argument,count.error().message);
        auto packed=*count?pack(item.tensor,options.max_output_bytes):Tensor::zeros(dtype,{1},options.max_output_bytes);if(!packed)return failure(Error::Code::gguf_error,packed.error().message);
        auto physical=contiguous_layout(dtype==DType::u8?DType::i8:dtype,{*count?*count:std::size_t(1)});if(!physical)return failure(Error::Code::invalid_argument,physical.error().message);owners.push_back(std::move(*packed));views.push_back({item.name,{std::move(*physical),owners.back().view().storage}});
        const auto key=prefix(i);options.string_metadata.push_back({key+"name",item.name});options.string_metadata.push_back({key+"dtype",std::string(dtype_name(dtype))});options.string_metadata.push_back({key+"shape",encode_shape(item.tensor.layout.shape)});}
    auto image=write_gguf(architecture,views,std::move(options));if(!image)return failure(Error::Code::gguf_error,image.error().message);return std::move(*image);
});}
Result<Checkpoint> load(cx::Bytes image,LoadLimits limits,gguf::Limits gguf_limits){return guarded([&]()->Result<Checkpoint>{
    gguf_limits.max_tensors=std::min(gguf_limits.max_tensors,limits.max_entries);auto parsed=gguf::read(image,gguf_limits);if(!parsed)return failure(Error::Code::gguf_error,parsed.error().message);if(parsed->version!=3||parsed->tensors.size()>limits.max_entries)return failure(Error::Code::invalid_format,"Checkpoint requires GGUF v3 within the entry limit");
    std::map<std::string_view,const gguf::MetadataEntry*,std::less<>> metadata;for(const auto& entry:parsed->metadata)metadata.emplace(entry.key,&entry);
    auto text=[&](std::string_view key)->Result<std::string_view>{auto at=metadata.find(key);if(at==metadata.end())return failure(key==step_metadata_key?Error::Code::missing_step:Error::Code::invalid_format,"Checkpoint metadata is missing: "+std::string(key));auto value=std::get_if<std::string>(&at->second->value);if(at->second->type!=8||!value)return failure(Error::Code::invalid_format,"Checkpoint metadata is not Text: "+std::string(key));return std::string_view(*value);};
    auto arch=text("general.architecture"),format=text(format_metadata_key),step=text(step_metadata_key);if(!arch)return std::unexpected(arch.error());if(!format)return std::unexpected(format.error());if(!step)return std::unexpected(step.error());if(*arch!=architecture||*format!=format_version||step->empty())return failure(Error::Code::invalid_format,"Checkpoint architecture, format or step is invalid");
    Checkpoint output{std::string(*step),{}};output.tensors.reserve(parsed->tensors.size());std::set<std::string> names;std::size_t total=0;
    for(std::size_t i=0;i<parsed->tensors.size();++i){const auto key=prefix(i);auto name=text(key+"name"),dtype_text=text(key+"dtype"),shape_text=text(key+"shape");if(!name)return std::unexpected(name.error());if(!dtype_text)return std::unexpected(dtype_text.error());if(!shape_text)return std::unexpected(shape_text.error());if(!names.insert(std::string(*name)).second)return failure(Error::Code::duplicate_name,"Checkpoint manifest repeats a tensor name");
        auto dtype=dtype_value(*dtype_text);if(!dtype)return std::unexpected(dtype.error());auto shape=decode_shape(*shape_text);if(!shape)return std::unexpected(shape.error());auto layout=contiguous_layout(*dtype,*shape);if(!layout)return failure(Error::Code::invalid_format,layout.error().message);auto bytes=required_bytes(*layout),count=elements(*shape);if(!bytes)return failure(Error::Code::invalid_format,bytes.error().message);if(!count)return failure(Error::Code::invalid_format,count.error().message);if(*bytes>limits.max_total_tensor_bytes-total)return failure(Error::Code::limit_exceeded,"Checkpoint restored data exceeds the total tensor byte budget");
        auto info=std::find_if(parsed->tensors.begin(),parsed->tensors.end(),[&](const gguf::TensorInfo& value){return value.name==*name;});if(info==parsed->tensors.end()||info->type!=physical_type(*dtype)||info->dimensions.size()!=1||info->dimensions[0]!=(*count?*count:std::size_t(1)))return failure(Error::Code::invalid_format,"Checkpoint physical tensor differs from its logical manifest");
        const auto physical_bytes=*count?*bytes:element_size(*dtype);auto stored=gguf::load_tensor(*parsed,image,*name,physical_bytes);if(!stored)return failure(Error::Code::gguf_error,stored.error().message);
        auto restored=*count?Tensor::from_bytes(*dtype,*shape,stored->view().storage,limits.max_total_tensor_bytes-total):Tensor::allocate(*dtype,*shape,limits.max_total_tensor_bytes-total);if(!restored)return failure(Error::Code::gguf_error,restored.error().message);total+=*bytes;output.tensors.emplace_back(std::string(*name),std::move(*restored));}
    return output;
});}
}
