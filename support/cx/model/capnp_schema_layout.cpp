// SPDX-License-Identifier: Apache-2.0
#include "capnp_schema_layout.hpp"
#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <utility>
namespace cx::model::capnp::schema {
unsigned ResolvedType::data_bits() const noexcept {
    switch(kind) {
    case WireType::boolean:return 1;
    case WireType::int8:case WireType::uint8:return 8;
    case WireType::int16:case WireType::uint16:case WireType::enumeration:return 16;
    case WireType::int32:case WireType::uint32:case WireType::float32:return 32;
    case WireType::int64:case WireType::uint64:case WireType::float64:return 64;
    default:return 0;
    }
}
bool ResolvedType::is_pointer() const noexcept {
    return kind==WireType::text||kind==WireType::data||kind==WireType::list||kind==WireType::structure;
}
namespace {
struct Failure { Error error; };
[[noreturn]] void fail(Location location,std::string message) { throw Failure{{location,std::move(message)}}; }
bool identifier(std::string_view value) {
    auto first=[](char c){return(c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';};
    if(value.empty()||!first(value.front()))return false;
    for(char c:value)if(!first(c)&&!(c>='0'&&c<='9'))return false;
    return true;
}
struct Entry { const Declaration* declaration; std::string scope; };
struct Catalog {
    const Document& source;
    LayoutOptions options;
    std::map<std::string,Entry,std::less<>> entries;
    std::size_t defaults=0;
    Catalog(const Document& document,LayoutOptions limits):source(document),options(limits){}
    static std::optional<WireType> builtin(std::string_view name) {
        static const std::map<std::string_view,WireType> names{
            {"Void",WireType::void_},{"Bool",WireType::boolean},{"Int8",WireType::int8},{"Int16",WireType::int16},
            {"Int32",WireType::int32},{"Int64",WireType::int64},{"UInt8",WireType::uint8},{"UInt16",WireType::uint16},
            {"UInt32",WireType::uint32},{"UInt64",WireType::uint64},{"Float32",WireType::float32},
            {"Float64",WireType::float64},{"Text",WireType::text},{"Data",WireType::data},{"List",WireType::list}};
        auto at=names.find(name);return at==names.end()?std::nullopt:std::optional{at->second};
    }
    void gather(const std::vector<Declaration>& declarations,const std::string& scope,std::size_t depth) {
        if(declarations.empty())return;
        if(depth>options.max_depth)fail({},"Schema declaration nesting exceeds the configured limit");
        for(const auto& declaration:declarations) {
            if(entries.size()>=options.max_declarations)fail(declaration.location,"Schema declaration count exceeds its limit");
            if(!identifier(declaration.name)||builtin(declaration.name))fail(declaration.location,"Invalid or reserved schema declaration name");
            if(declaration.id && ((*declaration.id>>63)==0))fail(declaration.location,"Explicit type IDs must have the high bit set");
            const auto full=scope.empty()?declaration.name:scope+"."+declaration.name;
            if(!entries.emplace(full,Entry{&declaration,scope}).second)fail(declaration.location,"Duplicate schema declaration name");
            gather(declaration.nested,full,depth+1);
        }
    }
    std::string lookup(std::string_view name,std::string scope,Location location) const {
        if(name.starts_with('.')) { auto absolute=std::string(name.substr(1));if(entries.contains(absolute))return absolute; }
        else for(;;) {
            const auto candidate=scope.empty()?std::string(name):scope+"."+std::string(name);
            if(entries.contains(candidate))return candidate;
            if(scope.empty())break;
            auto dot=scope.rfind('.');scope=dot==std::string::npos?std::string{}:scope.substr(0,dot);
        }
        fail(location,"Unresolved schema type: "+std::string(name));
    }
    ResolvedType resolve(const Type& type,const std::string& scope,Location location,std::size_t depth=0) const {
        if(depth>options.max_depth)fail(location,"Schema type nesting exceeds the configured limit");
        if(auto primitive=builtin(type.name)) {
            ResolvedType result{*primitive,{},{}};
            if(*primitive==WireType::list) {
                if(type.arguments.size()!=1)fail(location,"List requires exactly one element type");
                result.arguments.push_back(resolve(type.arguments[0],scope,location,depth+1));
            } else if(!type.arguments.empty())fail(location,"Primitive types do not accept type parameters");
            return result;
        }
        if(!type.arguments.empty())fail(location,"Generic schema types are not supported by native bound layout");
        const auto full=lookup(type.name,scope,location);
        const auto* declaration=entries.at(full).declaration;
        if(declaration->kind==Kind::interface_type)
            fail(location,"Interface values require the native capability/RPC binding");
        return {declaration->kind==Kind::enumeration?WireType::enumeration:WireType::structure,full,{}};
    }
    DefaultValue implicit(const ResolvedType& type) const {
        DefaultValue result;
        if(type.kind==WireType::enumeration) {
            for(const auto& item:entries.at(type.declaration).declaration->enumerators)
                if(item.ordinal==0){result.text=item.name;break;}
        }
        return result;
    }
};
bool well_formed_utf8(std::string_view text) {
    for(std::size_t i=0;i<text.size();) {
        auto first=static_cast<unsigned char>(text[i++]);if(first<128)continue;
        unsigned count;std::uint32_t value,minimum;
        if(first>=0xc2&&first<=0xdf){count=1;value=first&31;minimum=128;}
        else if(first>=0xe0&&first<=0xef){count=2;value=first&15;minimum=2048;}
        else if(first>=0xf0&&first<=0xf4){count=3;value=first&7;minimum=65536;}else return false;
        if(count>text.size()-i)return false;
        for(unsigned j=0;j<count;++j){auto b=static_cast<unsigned char>(text[i++]);if((b&192)!=128)return false;value=(value<<6)|(b&63);}
        if(value<minimum||value>0x10ffff||(value>=0xd800&&value<=0xdfff))return false;
    }
    return true;
}
class Defaults {
    Catalog& catalog;
    std::string_view source;
    std::string scope;
    Location origin;
    std::size_t cursor=0;
    [[noreturn]] void error(std::string message) const {
        fail(origin,std::move(message));
    }
    void space(){for(;;){while(cursor<source.size()&&(source[cursor]==' '||source[cursor]=='\t'||source[cursor]=='\r'||source[cursor]=='\n'))++cursor;if(cursor<source.size()&&source[cursor]=='#'){while(cursor<source.size()&&source[cursor]!='\n')++cursor;}else break;}}
    bool eat(char value){space();if(cursor<source.size()&&source[cursor]==value){++cursor;return true;}return false;}
    std::string name(){space();const auto begin=cursor;while(cursor<source.size()){char c=source[cursor];if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='.')++cursor;else break;}if(begin==cursor)error("Expected a schema default name");return std::string(source.substr(begin,cursor-begin));}
    std::string qualified_enum_name() {
        auto component = [&]() {
            space();
            const auto begin = cursor;
            while (cursor < source.size()) {
                const char c = source[cursor];
                if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '_') ++cursor;
                else break;
            }
            const auto part = source.substr(begin, cursor - begin);
            if (!identifier(part)) error("Expected an enum default name");
            return part;
        };
        std::string result(component());
        while (eat('.')) {
            result += '.';
            result += component();
        }
        return result;
    }
    std::string_view token(){space();const auto begin=cursor;while(cursor<source.size()){char c=source[cursor];if(c==','||c==']'||c==')'||c==' '||c=='\t'||c=='\r'||c=='\n'||c=='#')break;++cursor;}if(begin==cursor)error("Expected a schema default value");return source.substr(begin,cursor-begin);}
    static int hex(char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;return -1;}
    std::uint32_t unicode(unsigned digits){std::uint32_t value=0;for(unsigned i=0;i<digits;++i){if(cursor==source.size()||hex(source[cursor])<0)error("Invalid Unicode escape in Text default");value=(value<<4)|static_cast<unsigned>(hex(source[cursor++]));}return value;}
    void utf8(std::string& text,std::uint32_t value){
        if(value>0x10ffff||(value>=0xd800&&value<=0xdfff))error("Unicode escape is outside the Unicode scalar range");
        if(value<128)text.push_back(static_cast<char>(value));
        else if(value<2048){text.push_back(static_cast<char>(0xc0|(value>>6)));text.push_back(static_cast<char>(0x80|(value&63)));}
        else if(value<65536){text.push_back(static_cast<char>(0xe0|(value>>12)));text.push_back(static_cast<char>(0x80|((value>>6)&63)));text.push_back(static_cast<char>(0x80|(value&63)));}
        else{text.push_back(static_cast<char>(0xf0|(value>>18)));text.push_back(static_cast<char>(0x80|((value>>12)&63)));text.push_back(static_cast<char>(0x80|((value>>6)&63)));text.push_back(static_cast<char>(0x80|(value&63)));}}
    std::string text(){
        if(!eat('"'))error("Text default requires a quoted string");std::string out;
        while(cursor<source.size()) {
            char c=source[cursor++];if(c=='"'){if(!well_formed_utf8(out))error("Text default is not valid UTF-8");return out;}
            if(c=='\n'||c=='\r'||c=='\0')error("Unescaped control character in Text default");
            if(c!='\\'){out.push_back(c);continue;}
            if(cursor==source.size())error("Unterminated Text default escape");char escaped=source[cursor++];
            switch(escaped){case '\\':out.push_back('\\');break;case '"':out.push_back('"');break;case '\'':out.push_back('\'');break;
            case 'n':out.push_back('\n');break;case 'r':out.push_back('\r');break;case 't':out.push_back('\t');break;case 'b':out.push_back('\b');break;case 'f':out.push_back('\f');break;case '0':out.push_back('\0');break;
            case 'x':{auto value=unicode(2);out.push_back(static_cast<char>(value));break;}
            case 'u':{auto value=unicode(4);if(value>=0xd800&&value<=0xdbff){if(cursor+2>source.size()||source.substr(cursor,2)!="\\u")error("Missing low surrogate in Text default");cursor+=2;auto low=unicode(4);if(low<0xdc00||low>0xdfff)error("Invalid low surrogate in Text default");value=0x10000+((value-0xd800)<<10)+(low-0xdc00);}utf8(out,value);break;}
            case 'U':utf8(out,unicode(8));break;default:error("Unsupported Text default escape");}
        }
        error("Unterminated Text default");
    }
    std::string data(){space();if(source.substr(cursor,3)!="0x\"")error("Data default requires 0x followed by quoted hexadecimal bytes");cursor+=3;std::string bytes;int high=-1;
        while(cursor<source.size()){char c=source[cursor++];if(c=='"'){if(high>=0)error("Data default contains an odd number of hexadecimal digits");return bytes;}if(c==' '||c=='\t'||c=='\r'||c=='\n')continue;int digit=hex(c);if(digit<0)error("Data default contains a non-hexadecimal digit");if(high<0)high=digit;else{bytes.push_back(static_cast<char>((high<<4)|digit));high=-1;}}
        error("Unterminated Data default");}
    DefaultValue integer(const ResolvedType& type){
        auto value=token();bool negative=false;if(value.starts_with('-')||value.starts_with('+')){negative=value.front()=='-';value.remove_prefix(1);}int base=10;if(value.starts_with("0x")||value.starts_with("0X")){base=16;value.remove_prefix(2);}std::uint64_t magnitude=0;
        auto [end,ec]=std::from_chars(value.data(),value.data()+value.size(),magnitude,base);
        if(value.empty()||ec!=std::errc{}||end!=value.data()+value.size())error("Invalid or overflowing integer default");
        const auto bits=type.data_bits();const bool signed_type=type.kind==WireType::int8||type.kind==WireType::int16||type.kind==WireType::int32||type.kind==WireType::int64;
        if(signed_type){const auto edge=std::uint64_t(1)<<(bits-1);if((negative&&magnitude>edge)||(!negative&&magnitude>=edge))error("Integer default is outside its signed wire type");}
        else if((negative&&magnitude!=0)||(bits<64&&magnitude>=(std::uint64_t(1)<<bits)))error("Integer default is outside its unsigned wire type");
        DefaultValue out;out.explicit_value=true;out.bits=negative?std::uint64_t(0)-magnitude:magnitude;if(bits<64)out.bits&=(std::uint64_t(1)<<bits)-1;return out;
    }
public:
    Defaults(Catalog& c,std::string_view input,std::string context,Location location):catalog(c),source(input),scope(std::move(context)),origin(location){}
    DefaultValue value(const ResolvedType& type,std::size_t depth=0){
        if(depth>catalog.options.max_depth)error("Default value nesting exceeds its limit");
        if(++catalog.defaults>catalog.options.max_default_values)error("Default value count exceeds its limit");
        DefaultValue out;out.explicit_value=true;
        switch(type.kind){
        case WireType::void_:if(name()!="void")error("Void default must be void");break;
        case WireType::boolean:{auto word=name();if(word!="true"&&word!="false")error("Bool default must be true or false");out.bits=word=="true";break;}
        case WireType::int8:case WireType::int16:case WireType::int32:case WireType::int64:case WireType::uint8:case WireType::uint16:case WireType::uint32:case WireType::uint64:return integer(type);
        case WireType::float32:case WireType::float64:{auto number=token();if(number.starts_with('+'))number.remove_prefix(1);if(type.kind==WireType::float32){float n=0;auto [end,ec]=std::from_chars(number.data(),number.data()+number.size(),n);if(ec!=std::errc{}||end!=number.data()+number.size()||!std::isfinite(n))error("Floating default must be a finite Float32 literal");out.bits=std::bit_cast<std::uint32_t>(n);}else{double n=0;auto [end,ec]=std::from_chars(number.data(),number.data()+number.size(),n);if(ec!=std::errc{}||end!=number.data()+number.size()||!std::isfinite(n))error("Floating default must be a finite Float64 literal");out.bits=std::bit_cast<std::uint64_t>(n);}break;}
        case WireType::text:out.text=text();break;
        case WireType::data:out.text=data();break;
        case WireType::enumeration:{auto symbol=qualified_enum_name();auto dot=symbol.rfind('.');auto member=dot==std::string::npos?symbol:symbol.substr(dot+1);if(dot!=std::string::npos){auto prefix=catalog.lookup(symbol.substr(0,dot),scope,origin);if(prefix!=type.declaration)error("Enum default names a different enum type");}bool found=false;for(const auto& candidate:catalog.entries.at(type.declaration).declaration->enumerators)if(candidate.name==member){out.text=member;out.bits=candidate.ordinal;found=true;break;}if(!found)error("Enum default does not name an enumerator");break;}
        case WireType::list:{if(!eat('['))error("List default requires brackets");if(eat(']'))break;for(;;){out.elements.push_back(value(type.arguments.at(0),depth+1));if(eat(']'))break;if(!eat(','))error("Expected a comma in List default");if(eat(']'))break;}break;}
        case WireType::structure:{if(!eat('('))error("Struct default requires named assignments in parentheses");if(eat(')'))break;std::set<std::string> names;std::size_t union_fields=0;for(;;){auto member=name();if(member.find('.')!=std::string::npos||!names.insert(member).second)error("Invalid or duplicate member in struct default");if(!eat('='))error("Expected equals in struct default");const auto* declaration=catalog.entries.at(type.declaration).declaration;const Field* selected=nullptr;for(const auto& field:declaration->fields)if(field.name==member){selected=&field;break;}if(!selected)error("Unknown member in struct default");if(selected->union_member&&++union_fields>1)error("Struct default selects more than one union arm");auto field_type=catalog.resolve(selected->type,type.declaration,selected->location);out.names.push_back(member);auto outer_scope=scope;scope=type.declaration;out.elements.push_back(value(field_type,depth+1));scope=std::move(outer_scope);if(eat(')'))break;if(!eat(','))error("Expected a comma in struct default");if(eat(')'))break;}break;}
        }
        return out;
    }
    DefaultValue run(const ResolvedType& type){auto out=value(type);space();if(cursor!=source.size())error("Unexpected trailing expression in schema default");return out;}
};

// Aligned power-of-two free ranges. Choosing the smallest fitting range retains
// lower-ordinal locations while permitting later fields to consume padding.
struct DataArea {
    std::uint32_t words=0;
    std::map<unsigned,std::uint64_t> free;
    std::uint64_t allocate(unsigned bits,Location location) {
        auto range=free.lower_bound(bits);
        unsigned size;std::uint64_t begin;
        if(range==free.end()) {
            if(words==65535)fail(location,"Struct data section exceeds 65535 words");
            begin=static_cast<std::uint64_t>(words++)*64;size=64;
        } else {size=range->first;begin=range->second;free.erase(range);}
        while(size>bits){size/=2;free.emplace(size,begin+size);}
        return begin;
    }
    bool expand(std::uint64_t begin,unsigned old_bits,unsigned new_bits) {
        if(new_bits>64||begin%new_bits!=0)return false;
        std::vector<unsigned> consumed;
        for(auto width=old_bits;width<new_bits;width*=2) {
            auto range=free.find(width);
            if(range==free.end()||range->second!=begin+width)return false;
            consumed.push_back(width);
        }
        for(auto width:consumed)free.erase(width);
        return true;
    }
};
struct UnionArea {
    struct DataSlot { std::uint64_t begin;unsigned bits; };
    std::vector<DataSlot> data;
    std::optional<std::uint16_t> pointer;
    std::uint64_t allocate_data(DataArea& parent,unsigned bits,Location location) {
        std::optional<std::size_t> fitting;
        for(std::size_t i=0;i<data.size();++i)
            if(data[i].bits>=bits&&(!fitting||data[i].bits<data[*fitting].bits))fitting=i;
        if(fitting)return data[*fitting].begin;
        for(auto& slot:data)if(parent.expand(slot.begin,slot.bits,bits)){slot.bits=bits;return slot.begin;}
        const auto begin=parent.allocate(bits,location);data.push_back({begin,bits});return begin;
    }
};
template<class Item> std::vector<const Item*> by_ordinal(const std::vector<Item>& items,Location origin,std::size_t limit) {
    if(items.size()>limit)fail(origin,"Schema member count exceeds the configured limit");
    std::vector<const Item*> sorted;sorted.reserve(items.size());std::set<std::string> names;
    for(const auto& item:items){if(!identifier(item.name)||!names.insert(item.name).second)fail(item.location,"Invalid or duplicate schema member name");sorted.push_back(&item);}
    std::sort(sorted.begin(),sorted.end(),[](const Item* a,const Item* b){return a->ordinal<b->ordinal;});
    for(std::size_t i=0;i<sorted.size();++i)if(sorted[i]->ordinal!=i)fail(sorted[i]->location,"Schema ordinals must be consecutive starting at zero");
    return sorted;
}
StructureLayout structure(Catalog& catalog,const std::string& name,const Declaration& source) {
    if(!source.enumerators.empty())fail(source.location,"Struct declarations cannot contain enum members");
    const auto sorted=by_ordinal(source.fields,source.location,catalog.options.max_fields);
    StructureLayout result;result.name=name;result.id=source.id;result.location=source.location;
    std::size_t union_count=0;for(auto* field:sorted)union_count+=field->union_member;
    if(union_count==1)fail(source.location,"Native union layout requires at least two anonymous union arms");
    DataArea data;UnionArea shared;std::uint32_t pointers=0;std::uint16_t next_discriminant=0;
    auto allocate_pointer=[&](Location location){if(pointers==65535)fail(location,"Struct pointer section exceeds 65535 slots");return static_cast<std::uint16_t>(pointers++);};
    for(const auto* field:sorted) {
        FieldLayout output;output.name=field->name;output.ordinal=field->ordinal;output.location=field->location;
        output.type=catalog.resolve(field->type,name,field->location);
        if(field->default_expression)output.default_value=Defaults(catalog,*field->default_expression,name,field->location).run(output.type);
        else output.default_value=catalog.implicit(output.type);
        if(field->union_member) {
            if(next_discriminant==1)result.discriminant_bit_offset=data.allocate(16,field->location);
            output.discriminant=next_discriminant++;
        }
        if(output.type.is_pointer()) {
            output.storage=FieldStorage::pointer;
            if(field->union_member){if(!shared.pointer)shared.pointer=allocate_pointer(field->location);output.pointer_index=*shared.pointer;}
            else output.pointer_index=allocate_pointer(field->location);
        } else if(auto width=output.type.data_bits()) {
            output.storage=FieldStorage::data;
            output.bit_offset=field->union_member?shared.allocate_data(data,width,field->location):data.allocate(width,field->location);
        }
        result.fields.push_back(std::move(output));
    }
    result.sections={static_cast<std::uint16_t>(data.words),static_cast<std::uint16_t>(pointers)};
    return result;
}
} // namespace
std::expected<LayoutDocument,Error> layout_document(const Document& source,LayoutOptions options) {
    try {
        if(options.require_file_id&&(source.file_id>>63)==0)fail(source.file_id_location.value_or(Location{}),"A standard schema file ID must have the high bit set");
        if(!source.imports.empty())fail(source.imports.front().location,"Imported schemas require an explicitly resolved document set");
        Catalog catalog{source,options};catalog.gather(source.declarations,{},0);
        LayoutDocument result;result.file_id=source.file_id;result.file_id_location=source.file_id_location;std::size_t fields=0;
        for(const auto& [name,entry]:catalog.entries) {
            const auto& source_type=*entry.declaration;
            // Interfaces are catalogued as source declarations but never receive
            // wire layouts here. A generic interface signature can therefore
            // coexist with concrete data declarations without specialization.
            if(source_type.kind!=Kind::interface_type && !source_type.generic_parameters.empty())
                fail(source_type.location,"Generic declarations require an explicit concrete specialization before layout");
            const auto count=source_type.kind==Kind::enumeration?source_type.enumerators.size():source_type.fields.size();
            if(count>options.max_fields||fields>options.max_fields-count)fail(source_type.location,"Total schema member count exceeds its configured limit");fields+=count;
            if(source_type.kind!=Kind::enumeration)continue;
            if(!source_type.fields.empty()||!source_type.nested.empty())fail(source_type.location,"Enum declarations cannot contain fields or nested types");
            auto members=by_ordinal(source_type.enumerators,source_type.location,options.max_fields);
            if(members.empty())fail(source_type.location,"Enums require an ordinal-zero enumerator");
            EnumerationLayout output;output.name=name;output.id=source_type.id;output.location=source_type.location;
            for(auto* member:members)output.enumerators.push_back(*member);
            result.enumerations.push_back(std::move(output));
        }
        for(const auto& [name,entry]:catalog.entries)
            if(entry.declaration->kind==Kind::structure)result.structures.push_back(structure(catalog,name,*entry.declaration));
        return result;
    } catch(const Failure& failure) { return std::unexpected(failure.error); }
}
} // namespace cx::model::capnp::schema
