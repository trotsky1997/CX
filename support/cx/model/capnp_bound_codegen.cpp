// SPDX-License-Identifier: Apache-2.0
#include "capnp_bound_codegen.hpp"
#include <algorithm>
#include <charconv>
#include <map>
#include <locale>
#include <set>
#include <sstream>
#include <utility>
namespace cx::model::capnp::schema {
namespace {
struct Failure { Error error; };
[[noreturn]] void fail(Location where,std::string message){throw Failure{{where,std::move(message)}};}
bool plain_identifier(std::string_view value){
    auto first=[](char c){return(c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';};
    if(value.empty()||!first(value.front()))return false;
    for(char c:value)if(!first(c)&&!(c>='0'&&c<='9'))return false;return true;
}
bool keyword(std::string_view value){
    static const std::set<std::string_view> words{"alignas","alignof","and","and_eq","asm","auto","bitand","bitor","bool","break","case","catch","char","char8_t","char16_t","char32_t","class","compl","concept","const","consteval","constexpr","constinit","const_cast","continue","co_await","co_return","co_yield","decltype","default","delete","do","double","dynamic_cast","else","enum","explicit","export","extern","false","float","for","friend","goto","if","inline","int","long","module","mutable","namespace","new","noexcept","not","not_eq","nullptr","operator","or","or_eq","private","protected","public","register","reinterpret_cast","requires","return","short","signed","sizeof","static","static_assert","static_cast","struct","switch","template","this","thread_local","throw","true","try","typedef","typeid","typename","union","unsigned","using","virtual","void","volatile","wchar_t","while","xor","xor_eq"};
    return words.contains(value);
}
std::string safe_name(std::string source){
    for(char& c:source)if(c=='.')c='_';
    if(!plain_identifier(source))fail({},"Schema name cannot be represented as a C++ identifier");
    if(source.starts_with('_'))source="capnp"+source;
    for(auto at=source.find("__");at!=std::string::npos;at=source.find("__"))source.replace(at,2,"_x_");
    if(keyword(source))source+='_';return source;
}
std::string quote(std::string_view input){
    std::string result="\"";
    for(unsigned char c:input){
        if(c=='"'||c=='\\'){result+='\\';result+=static_cast<char>(c);}
        else if(c>=32&&c<127)result+=static_cast<char>(c);
        else{result+='\\';result+=static_cast<char>('0'+((c>>6)&7));result+=static_cast<char>('0'+((c>>3)&7));result+=static_cast<char>('0'+(c&7));}
    }
    result+='"';return result;
}
std::string hex(std::uint64_t bits,unsigned width=64){
    if(width<64)bits&=(std::uint64_t(1)<<width)-1;
    char buffer[16];auto [end,ec]=std::to_chars(buffer,buffer+sizeof(buffer),bits,16);
    if(ec!=std::errc{})fail({},"Cannot represent the default integer bits");
    return "0x"+std::string(buffer,end)+(width==64?"ULL":"u");
}
struct Generator {
    const LayoutDocument& layout;
    BoundCodegenOptions options;
    std::map<std::string,std::string> names;
    std::map<std::string,const StructureLayout*> structures;
    std::map<std::string,const EnumerationLayout*> enumerations;
    std::map<std::string,std::map<std::string,std::string>> members;
    std::map<std::string,std::map<std::string,std::string>> enum_members;
    std::vector<const StructureLayout*> order;
    std::map<std::string,unsigned> visiting;
    std::vector<std::string> namespace_parts;
    std::ostringstream out;
    Generator(const LayoutDocument& document,BoundCodegenOptions settings):layout(document),options(settings){out.imbue(std::locale::classic());}
    void budget(){if(out.tellp()>static_cast<std::streamoff>(options.max_output_bytes))fail({},"Generated C++ exceeds the configured output byte limit");}
    void prepare(std::string_view cpp_namespace){
        if(cpp_namespace.empty())fail({},"C++ namespace must not be empty");
        for(std::size_t begin=0;begin<cpp_namespace.size();){auto end=cpp_namespace.find("::",begin);auto part=cpp_namespace.substr(begin,end==std::string_view::npos?cpp_namespace.size()-begin:end-begin);
            if(!plain_identifier(part)||keyword(part)||part.starts_with('_')||part.find("__")!=std::string_view::npos)fail({},"Invalid or reserved C++ namespace component");
            namespace_parts.emplace_back(part);if(end==std::string_view::npos)break;begin=end+2;if(begin==cpp_namespace.size())fail({},"C++ namespace ends with an empty component");}
        std::set<std::string> used{"CxCapnpFieldMetadata"};
        auto register_type=[&](const std::string& schema){auto candidate=safe_name(schema);while(used.contains(candidate))candidate+="_type";used.insert(candidate);names.emplace(schema,std::move(candidate));};
        for(const auto& declaration:layout.enumerations){register_type(declaration.name);enumerations.emplace(declaration.name,&declaration);}
        for(const auto& declaration:layout.structures){register_type(declaration.name);structures.emplace(declaration.name,&declaration);}
        for(const auto& declaration:layout.enumerations){std::set<std::string> used_members;for(const auto& member:declaration.enumerators){auto candidate=safe_name(member.name);while(used_members.contains(candidate))candidate+="_value";used_members.insert(candidate);enum_members[declaration.name].emplace(member.name,std::move(candidate));}}
        for(const auto& declaration:layout.structures){std::set<std::string> used_members{"cx_capnp","cx_fields","cx_which","Which","cx_file_id","cx_type_id","cx_field_metadata",names.at(declaration.name)};
            for(const auto& member:declaration.fields){auto candidate=safe_name(member.name);while(used_members.contains(candidate))candidate+="_field";used_members.insert(candidate);members[declaration.name].emplace(member.name,std::move(candidate));}}
    }
    void dependencies(const ResolvedType& type,std::set<std::string>& result){
        if(type.kind==WireType::structure)result.insert(type.declaration);
        for(const auto& argument:type.arguments)dependencies(argument,result);
    }
    void visit(const StructureLayout& declaration,std::size_t depth=0){
        if(depth>options.layout.max_depth)fail(declaration.location,"Owning type dependency nesting exceeds its configured limit");
        auto& state=visiting[declaration.name];if(state==2)return;if(state==1)fail(declaration.location,"Recursive owning schema types require an explicit pointer-owner binding");state=1;
        std::set<std::string> required;for(const auto& field:declaration.fields)dependencies(field.type,required);
        for(const auto& name:required){auto at=structures.find(name);if(at==structures.end())fail(declaration.location,"Resolved struct type is absent from layout output");visit(*at->second,depth+1);}
        state=2;order.push_back(&declaration);
    }
    std::string type(const ResolvedType& value){
        switch(value.kind){
        case WireType::void_:return "std::monostate";case WireType::boolean:return "bool";
        case WireType::int8:return "std::int8_t";case WireType::int16:return "std::int16_t";case WireType::int32:return "std::int32_t";case WireType::int64:return "std::int64_t";
        case WireType::uint8:return "std::uint8_t";case WireType::uint16:return "std::uint16_t";case WireType::uint32:return "std::uint32_t";case WireType::uint64:return "std::uint64_t";
        case WireType::float32:return "float";case WireType::float64:return "double";
        case WireType::text:return "std::string";case WireType::data:return "::cx::Buffer";
        case WireType::structure:case WireType::enumeration:{auto at=names.find(value.declaration);if(at==names.end())fail({},"Unresolved generated C++ type");return at->second;}
        case WireType::list:if(value.arguments.size()!=1)fail({},"List layout must contain one element type");return "std::vector<"+type(value.arguments[0])+">";
        }
        fail({},"Unsupported resolved wire type");
    }
    std::string default_value(const ResolvedType& wire,const DefaultValue& value,std::size_t depth=0){
        if(depth>options.layout.max_depth)fail({},"Default code generation exceeds its nesting limit");
        const auto cpp=type(wire);const auto width=wire.data_bits();
        switch(wire.kind){
        case WireType::void_:return "std::monostate{}";
        case WireType::boolean:return value.bits?"true":"false";
        case WireType::int8:case WireType::int16:case WireType::int32:case WireType::int64:{const auto unsigned_cpp="std::uint"+std::to_string(width)+"_t";return "std::bit_cast<"+cpp+">("+unsigned_cpp+"{"+hex(value.bits,width)+"})";}
        case WireType::uint8:case WireType::uint16:case WireType::uint32:case WireType::uint64:return cpp+"{"+hex(value.bits,width)+"}";
        case WireType::float32:case WireType::float64:return "std::bit_cast<"+cpp+">(std::uint"+std::to_string(width)+"_t{"+hex(value.bits,width)+"})";
        case WireType::enumeration:{auto declaration=enumerations.at(wire.declaration);for(const auto& member:declaration->enumerators)if(member.ordinal==value.bits)return cpp+"::"+enum_members.at(wire.declaration).at(member.name);fail(declaration->location,"Enum default ordinal is not declared");}
        case WireType::text:if(value.text.empty())return "std::string{}";return "std::string("+quote(value.text)+", "+std::to_string(value.text.size())+")";
        case WireType::data:{if(value.text.empty())return "::cx::Buffer{}";std::string result="::cx::Buffer::copy(std::array<std::byte, "+std::to_string(value.text.size())+">{";for(std::size_t i=0;i<value.text.size();++i){if(i)result+=", ";result+="std::byte{"+hex(static_cast<unsigned char>(value.text[i]),8)+"}";}return result+"})";}
        case WireType::list:{if(value.elements.empty())return cpp+"{}";std::string result="[] { "+cpp+" value; value.reserve("+std::to_string(value.elements.size())+"); ";for(const auto& element:value.elements)result+="value.push_back("+default_value(wire.arguments.at(0),element,depth+1)+"); ";return result+"return value; }()";}
        case WireType::structure:{if(value.elements.empty())return cpp+"{}";if(value.names.size()!=value.elements.size())fail({},"Struct default assignments are incomplete");const auto& declaration=*structures.at(wire.declaration);std::string result="[] { "+cpp+" value{}; ";
            for(std::size_t i=0;i<value.names.size();++i){const FieldLayout* field=nullptr;for(const auto& candidate:declaration.fields)if(candidate.name==value.names[i]){field=&candidate;break;}if(!field)fail(declaration.location,"Struct default refers to an absent field");result+="value."+members.at(declaration.name).at(field->name)+" = "+default_value(field->type,value.elements[i],depth+1)+"; ";if(field->discriminant)result+="value.cx_which = "+cpp+"::Which::"+members.at(declaration.name).at(field->name)+"; ";}
            return result+"return value; }()";}
        }
        fail({},"Unsupported default value representation");
    }
    bool json_type(const ResolvedType& wire,std::set<std::string> seen={},std::size_t depth=0){
        if(depth>options.layout.max_depth)return false;
        if(wire.kind==WireType::data||wire.kind==WireType::void_||wire.kind==WireType::enumeration)return false;
        if(wire.kind==WireType::list)return json_type(wire.arguments.at(0),std::move(seen),depth+1);
        if(wire.kind!=WireType::structure)return true;
        if(!seen.insert(wire.declaration).second)return false;
        for(const auto& field:structures.at(wire.declaration)->fields)if(field.discriminant||!json_type(field.type,seen,depth+1))return false;
        return true;
    }
    void emit_enum(const EnumerationLayout& declaration){
        out<<"enum class "<<names.at(declaration.name)<<" : std::uint16_t {\n";
        for(const auto& member:declaration.enumerators)out<<"    "<<enum_members.at(declaration.name).at(member.name)<<" = "<<member.ordinal<<",\n";
        out<<"};\n\n";budget();
    }
    void emit_structure(const StructureLayout& declaration){
        const auto& cpp=names.at(declaration.name);out<<"struct "<<cpp<<" {\n";
        if(declaration.discriminant_bit_offset){out<<"    enum class Which : std::uint16_t {\n";for(const auto& field:declaration.fields)if(field.discriminant)out<<"        "<<members.at(declaration.name).at(field.name)<<" = "<<*field.discriminant<<",\n";out<<"    };\n    Which cx_which = static_cast<Which>(0);\n";}
        for(const auto& field:declaration.fields){out<<"    "<<type(field.type)<<" "<<members.at(declaration.name).at(field.name)<<" = "<<default_value(field.type,field.default_value)<<";\n";budget();}
        out<<"    static auto cx_capnp() {\n        namespace cp = ::cx::model::capnp;\n        return cp::wire_schema({"<<declaration.sections.data_words<<", "<<declaration.sections.pointer_count<<"}";
        for(const auto& field:declaration.fields){
            const auto& member=members.at(declaration.name).at(field.name);out<<",\n            ";
            if(field.discriminant)out<<"cp::union_case<&"<<cpp<<"::cx_which>("<<*declaration.discriminant_bit_offset<<", "<<*field.discriminant<<", ";
            if(field.storage==FieldStorage::none)out<<"cp::void_field("<<field.ordinal<<", ";
            else if(field.storage==FieldStorage::pointer)out<<"cp::pointer_field("<<field.ordinal<<", "<<field.pointer_index<<", ";
            else out<<"cp::scalar_field("<<field.ordinal<<", "<<field.bit_offset<<", ";
            out<<"::cx::model::field<&"<<cpp<<"::"<<member<<">("<<quote(field.name)<<").defaulted()";
            if(field.storage==FieldStorage::data)out<<", "<<default_value(field.type,field.default_value);
            out<<")";if(field.discriminant)out<<")";budget();
        }
        out<<");\n    }\n";
        bool json=options.emit_json_fields&&!declaration.discriminant_bit_offset;
        for(const auto& field:declaration.fields)json=json&&json_type(field.type);
        if(json)out<<"    static auto cx_fields() { return cx_capnp().model_fields(); }\n";
        if(options.emit_source_metadata){
            out<<"    inline static constexpr std::uint64_t cx_file_id = "<<hex(layout.file_id)<<";\n";
            out<<"    inline static constexpr std::uint64_t cx_type_id = "<<hex(declaration.id.value_or(0))<<";\n";
            out<<"    inline static constexpr std::array<CxCapnpFieldMetadata, "<<declaration.fields.size()<<"> cx_field_metadata{{\n";
            for(const auto& field:declaration.fields)out<<"        {"<<quote(field.name)<<", "<<field.ordinal<<", "<<(field.storage==FieldStorage::pointer?"true":"false")<<", "<<(field.storage==FieldStorage::pointer?field.pointer_index:field.bit_offset)<<", "<<field.type.data_bits()<<", "<<(field.discriminant?"true":"false")<<", "<<field.discriminant.value_or(0)<<"},\n";
            out<<"    }};\n";
        }
        out<<"};\n\n";budget();
    }
    std::string run(std::string_view cpp_namespace){
        prepare(cpp_namespace);for(const auto& declaration:layout.structures)visit(declaration);
        std::map<std::string,std::size_t> heights;
        for(const auto* declaration:order){
            std::set<std::string> required;for(const auto& field:declaration->fields)dependencies(field.type,required);
            std::size_t height=0;for(const auto& name:required)height=std::max(height,heights.at(name)+1);
            if(height>options.layout.max_depth)fail(declaration->location,"Owning type dependency nesting exceeds its configured limit");
            heights.emplace(declaration->name,height);
        }
        out<<"// Generated from a native Cap'n Proto schema layout.\n#pragma once\n#include <cx/model/capnp_model.hpp>\n#include <array>\n#include <bit>\n#include <cstddef>\n#include <cstdint>\n#include <string>\n#include <string_view>\n#include <variant>\n#include <vector>\n\n";
        for(const auto& part:namespace_parts)out<<"namespace "<<part<<" {\n";
        if(options.emit_source_metadata)out<<"struct CxCapnpFieldMetadata { std::string_view name; std::uint16_t ordinal; bool pointer; std::uint64_t slot; unsigned data_bits; bool union_member; std::uint16_t discriminant; };\n\n";
        for(const auto& declaration:layout.enumerations)emit_enum(declaration);
        for(const auto* declaration:order)emit_structure(*declaration);
        for(auto part=namespace_parts.rbegin();part!=namespace_parts.rend();++part)out<<"} // namespace "<<*part<<"\n";
        budget();return out.str();
    }
};
} // namespace
std::expected<std::string,Error> generate_bound_cpp(const Document& source,std::string_view cpp_namespace,BoundCodegenOptions options){
    auto layout=layout_document(source,options.layout);if(!layout)return std::unexpected(layout.error());
    try{Generator generator{*layout,options};return generator.run(cpp_namespace);}
    catch(const Failure& failure){return std::unexpected(failure.error);}
}
} // namespace cx::model::capnp::schema
