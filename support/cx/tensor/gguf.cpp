// SPDX-License-Identifier: Apache-2.0
#include "gguf.hpp"
#include <cmath>
#include "gguf_detail.hpp"
#include "half.hpp"
#include <algorithm>
#include <bit>
#include <cstring>
#include <limits>
#include <optional>
#include <set>
namespace cx::tensor::gguf {
namespace {
struct Failure{Error error;};
[[noreturn]] void fail(ErrorCode code,const char* text){throw Failure{{code,text}};}
struct Reader{
    cx::Bytes bytes;const Limits& limits;std::size_t cursor=0,total_arrays=0;
    cx::Bytes take(std::size_t count){if(cursor>bytes.size()||count>bytes.size()-cursor)fail(ErrorCode::bounds,"GGUF input is truncated");auto result=bytes.subspan(cursor,count);cursor+=count;return result;}
    std::uint64_t word(unsigned width){return gguf_detail::load(take(width),0,width);}
    std::string_view text(){auto count=word(8);if(count>limits.max_string_bytes||count>std::numeric_limits<std::size_t>::max())fail(ErrorCode::invalid_data,"GGUF string exceeds its byte limit");auto data=take(static_cast<std::size_t>(count));std::string_view value(reinterpret_cast<const char*>(data.data()),data.size());if(!gguf_detail::utf8(value))fail(ErrorCode::invalid_data,"GGUF string is not UTF-8");return value;}
    void skip(std::uint32_t type,std::size_t depth){
        if(depth>limits.max_array_depth)fail(ErrorCode::invalid_data,"GGUF nested array depth exceeds its limit");
        switch(type){case 0:case 1:take(1);break;case 2:case 3:take(2);break;case 4:case 5:case 6:take(4);break;case 10:case 11:case 12:take(8);break;
        case 7:if(word(1)>1)fail(ErrorCode::invalid_data,"GGUF boolean is not zero or one");break;case 8:text();break;
        case 9:{auto element=word(4),count=word(8);if(element>12||count>limits.max_array_elements||count>limits.max_total_array_elements-total_arrays)fail(ErrorCode::invalid_data,"GGUF array count or type exceeds its limit");total_arrays+=static_cast<std::size_t>(count);for(std::uint64_t i=0;i<count;++i)skip(static_cast<std::uint32_t>(element),depth+1);break;}
        default:fail(ErrorCode::invalid_data,"Unknown GGUF metadata value type");}
    }
    MetadataValue value(std::uint32_t type){switch(type){
        case 0:return static_cast<std::uint8_t>(word(1));case 1:return std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(word(1)));
        case 2:return static_cast<std::uint16_t>(word(2));case 3:return std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(word(2)));
        case 4:return static_cast<std::uint32_t>(word(4));case 5:return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(word(4)));
        case 6:return std::bit_cast<float>(static_cast<std::uint32_t>(word(4)));case 7:{auto v=word(1);if(v>1)fail(ErrorCode::invalid_data,"GGUF boolean is not zero or one");return v!=0;}
        case 8:return std::string(text());case 10:return word(8);case 11:return std::bit_cast<std::int64_t>(word(8));case 12:return std::bit_cast<double>(word(8));
        case 9:{auto element=word(4),count=word(8);if(element>12||count>limits.max_array_elements||count>limits.max_total_array_elements-total_arrays)fail(ErrorCode::invalid_data,"GGUF array count or type exceeds its limit");total_arrays+=static_cast<std::size_t>(count);const auto start=cursor;for(std::uint64_t i=0;i<count;++i)skip(static_cast<std::uint32_t>(element),1);Array result;result.element_type=static_cast<std::uint32_t>(element);result.count=count;result.bytes.reserve(cursor-start);for(auto byte:bytes.subspan(start,cursor-start))result.bytes.push_back(std::to_integer<std::uint8_t>(byte));return result;}
        default:fail(ErrorCode::invalid_data,"Unknown GGUF metadata value type");}}
};
std::uint64_t tensor_elements(const TensorInfo& info){std::uint64_t count=1;for(auto dim:info.dimensions){if(!dim||count>std::numeric_limits<std::uint64_t>::max()/dim)fail(ErrorCode::overflow,"GGUF tensor dimension product overflows");count*=dim;}return count;}
std::optional<std::uint64_t> payload_size(const TensorInfo& info){const auto type=gguf_detail::type(info.type);if(!type.values)return {};auto count=tensor_elements(info);if(info.dimensions.empty()||info.dimensions[0]%type.values)fail(ErrorCode::invalid_shape,"GGUF quantized row is not a whole block");if(count/type.values>std::numeric_limits<std::uint64_t>::max()/type.bytes)fail(ErrorCode::overflow,"GGUF tensor byte count overflows");return count/type.values*type.bytes;}
}
Result<std::size_t> encoded_tensor_bytes(const TensorInfo& info) {
    try {
        if(info.dimensions.empty()||info.dimensions.size()>4)
            return detail::fail(ErrorCode::invalid_shape,"GGUF tensor rank must be one to four");
        auto bytes=payload_size(info);
        if(!bytes)return detail::fail(ErrorCode::unsupported,"GGUF tensor encoded layout is unsupported");
        if(*bytes>std::numeric_limits<std::size_t>::max())
            return detail::fail(ErrorCode::overflow,"GGUF tensor byte count exceeds addressable size");
        return static_cast<std::size_t>(*bytes);
    } catch(const Failure& failure) { return std::unexpected(failure.error); }
}
Result<Document> read(cx::Bytes bytes,Limits limits){return detail::guard([&]()->Result<Document>{try{
    if(bytes.size()>limits.max_document_bytes)return detail::fail(ErrorCode::invalid_data,"GGUF document exceeds its byte budget");Reader reader{bytes,limits};auto magic=reader.take(4);if(std::memcmp(magic.data(),"GGUF",4)!=0)fail(ErrorCode::invalid_data,"GGUF magic is absent");
    Document output;output.version=static_cast<std::uint32_t>(reader.word(4));if(output.version!=2&&output.version!=3)fail(ErrorCode::unsupported,"Only little-endian GGUF v2/v3 is supported");output.tensor_count=reader.word(8);output.metadata_count=reader.word(8);
    if(output.tensor_count>limits.max_tensors||output.metadata_count>limits.max_metadata_entries)fail(ErrorCode::invalid_data,"GGUF directory exceeds entry limits");std::set<std::string> keys,names;
    for(std::uint64_t i=0;i<output.metadata_count;++i){MetadataEntry entry;entry.key=reader.text();if(!gguf_detail::key(entry.key)||!keys.insert(entry.key).second)fail(ErrorCode::invalid_data,"Invalid or duplicate GGUF metadata key");entry.type=static_cast<std::uint32_t>(reader.word(4));entry.value=reader.value(entry.type);
        if(entry.key=="general.alignment"){auto alignment=std::get_if<std::uint32_t>(&entry.value);if(!alignment||!*alignment||*alignment%8)fail(ErrorCode::invalid_data,"GGUF alignment must be a positive multiple of eight");output.alignment=*alignment;}
        output.metadata.push_back(std::move(entry));}
    for(std::uint64_t i=0;i<output.tensor_count;++i){TensorInfo info;info.name=reader.text();if(!gguf_detail::tensor_name(info.name)||!names.insert(info.name).second)fail(ErrorCode::invalid_data,"Invalid or duplicate GGUF tensor name");auto rank=reader.word(4);if(!rank||rank>4)fail(ErrorCode::invalid_shape,"GGUF tensor rank must be one to four");for(std::uint64_t d=0;d<rank;++d){auto extent=reader.word(8);if(!extent)fail(ErrorCode::invalid_shape,"GGUF dimensions must be positive");info.dimensions.push_back(extent);}info.type=static_cast<std::uint32_t>(reader.word(4));info.offset=reader.word(8);tensor_elements(info);output.tensors.push_back(std::move(info));}
    const auto remainder=reader.cursor%output.alignment;const auto padding=remainder?output.alignment-remainder:0;if(padding>bytes.size()-reader.cursor)fail(ErrorCode::bounds,"GGUF data alignment padding is truncated");output.data_offset=reader.cursor+static_cast<std::size_t>(padding);
    std::vector<std::pair<std::uint64_t,std::uint64_t>> known_ranges;
    known_ranges.reserve(output.tensors.size());
    for(const auto& info:output.tensors){
        if(info.offset%output.alignment||info.offset>bytes.size()-output.data_offset)
            fail(ErrorCode::bounds,"GGUF tensor offset is misaligned or outside payload");
        if(auto size=payload_size(info);size){
            if(*size>limits.max_tensor_bytes||*size>bytes.size()-output.data_offset-info.offset)
                fail(ErrorCode::bounds,"GGUF tensor payload exceeds its range or byte budget");
            known_ranges.emplace_back(info.offset,info.offset+*size);
        }
    }
    // Known tensor payloads must be disjoint, irrespective of directory order.
    // Unknown types remain metadata-readable; never guess their encoded extent.
    std::sort(known_ranges.begin(),known_ranges.end());
    for(std::size_t i=1;i<known_ranges.size();++i)
        if(known_ranges[i].first<known_ranges[i-1].second)
            fail(ErrorCode::invalid_data,"GGUF tensor payloads overlap");
    return output;
}catch(const Failure& failure){return std::unexpected(failure.error);}});}
Result<Tensor> load_tensor(const Document& document,cx::Bytes bytes,std::string_view name,std::size_t max_bytes){return detail::guard([&]()->Result<Tensor>{try{
    const auto found=std::find_if(document.tensors.begin(),document.tensors.end(),[&](const TensorInfo& value){return value.name==name;});if(found==document.tensors.end())return detail::fail(ErrorCode::index,"GGUF tensor name is absent");const auto& info=*found;
    if(info.dimensions.empty()||info.dimensions.size()>4)return detail::fail(ErrorCode::invalid_shape,"GGUF tensor rank must be one to four");auto size=payload_size(info);if(!size)return detail::fail(ErrorCode::unsupported,"GGUF tensor type has no CPU loader");
    if(document.data_offset>bytes.size()||info.offset>bytes.size()-document.data_offset||*size>bytes.size()-document.data_offset-info.offset)return detail::fail(ErrorCode::bounds,"GGUF tensor payload is truncated");
    Shape shape;for(auto at=info.dimensions.rbegin();at!=info.dimensions.rend();++at){if(*at>std::numeric_limits<std::size_t>::max())return detail::fail(ErrorCode::overflow,"GGUF dimension does not fit this CPU");shape.push_back(static_cast<std::size_t>(*at));}
    DType dtype;bool quantized=info.type==2||info.type==3||info.type==6||info.type==7||info.type==8||info.type==9;
    switch(info.type){case 0:dtype=DType::f32;break;case 1:dtype=DType::f16;break;case 30:dtype=DType::bf16;break;case 24:dtype=DType::i8;break;case 26:dtype=DType::i32;break;case 27:dtype=DType::i64;break;case 28:dtype=DType::f64;break;default:if(!quantized)return detail::fail(ErrorCode::unsupported,"GGUF tensor dtype is not represented by CPU Tensor");dtype=DType::f32;}
    auto output=Tensor::allocate(dtype,shape,max_bytes);if(!output)return std::unexpected(output.error());const auto source=bytes.subspan(document.data_offset+static_cast<std::size_t>(info.offset),static_cast<std::size_t>(*size));auto destination=output->view();auto count=elements(shape);if(!count)return std::unexpected(count.error());
    if(!quantized){const auto width=element_size(dtype);for(std::size_t i=0;i<*count;++i){auto bits=gguf_detail::load(source,i*width,static_cast<unsigned>(width));switch(width){case 1:{auto value=static_cast<std::uint8_t>(bits);std::memcpy(destination.storage.data()+i,&value,1);break;}case 2:{auto value=static_cast<std::uint16_t>(bits);std::memcpy(destination.storage.data()+i*2,&value,2);break;}case 4:{auto value=static_cast<std::uint32_t>(bits);std::memcpy(destination.storage.data()+i*4,&value,4);break;}case 8:std::memcpy(destination.storage.data()+i*8,&bits,8);break;}}}
    else{const auto block=gguf_detail::type(info.type);for(std::size_t i=0;i<*count;++i){const auto base=(i/32)*block.bytes,j=i%32;const auto scale=half_bits_to_float(static_cast<std::uint16_t>(gguf_detail::load(source,base,2)));
        if((info.type==2||info.type==8)&&!std::isfinite(scale))return detail::fail(ErrorCode::invalid_data,"GGML row scale must be finite");
        float value;
        if(info.type==8||info.type==9){const auto raw=std::to_integer<unsigned>(source[base+(info.type==8?2:4)+j]);const auto q=raw>=128?static_cast<int>(raw)-256:static_cast<int>(raw);value=scale*q;}
        else{const bool affine=info.type==3||info.type==7,five=info.type==6||info.type==7;const auto prefix=affine?4u:2u;const auto payload=prefix+(five?4u:0u);const auto packed=std::to_integer<unsigned>(source[base+payload+j%16]);int q=static_cast<int>((packed>>(j<16?0:4))&15u);if(five){const auto high=gguf_detail::load(source,base+prefix,4);q|=static_cast<int>(((high>>j)&1u)<<4);}if(!affine)q-=five?16:8;const float minimum=affine?half_bits_to_float(static_cast<std::uint16_t>(gguf_detail::load(source,base+2,2))):0;value=scale*q+minimum;}
        auto status=detail::linear(destination,i,value);if(!status)return std::unexpected(status.error());}}
    return std::move(*output);
}catch(const Failure& failure){return std::unexpected(failure.error);}});}
}
