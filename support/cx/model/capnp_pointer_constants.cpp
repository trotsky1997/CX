// SPDX-License-Identifier: Apache-2.0
#include "capnp_pointer_constants.hpp"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <limits>
#include <string_view>
#include <utility>

namespace cx::model::capnp::schema {
namespace {

bool digit(char c) { return c>='0' && c<='9'; }
bool alpha(char c) { return (c>='a' && c<='z') || (c>='A' && c<='Z') || c=='_'; }
bool space(char c) { return c==' ' || c=='\t' || c=='\r' || c=='\n'; }
int hex(char c) {
    if (digit(c)) return c-'0';
    if (c>='a' && c<='f') return c-'a'+10;
    if (c>='A' && c<='F') return c-'A'+10;
    return -1;
}

struct Failure { ConstantError error; };

class Resolver {
    const ConstantDeclaration& declaration;
    const LayoutDocument& layout;
    PointerConstantOptions options;
    std::string_view source;
    std::size_t pos=0, values=0, bytes=0;

    Location location(std::size_t at) const {
        Location loc=declaration.value_location;
        for (std::size_t i=0; i<at && i<source.size(); ++i) {
            ++loc.offset;
            if (source[i]=='\n') { ++loc.line; loc.column=1; }
            else ++loc.column;
        }
        return loc;
    }
    [[noreturn]] void fail(ConstantErrorCode code, std::string message,
                           std::size_t at) const {
        throw Failure{{code,location(at),std::move(message)}};
    }
    [[noreturn]] void invalid(std::string message, std::size_t at) const {
        fail(ConstantErrorCode::invalid_value,std::move(message),at);
    }
    char peek() const { return pos<source.size() ? source[pos] : '\0'; }
    void skip() {
        for (;;) {
            while (pos<source.size() && space(peek())) ++pos;
            if (peek()!='#') return;
            while (pos<source.size() && peek()!='\n') ++pos;
        }
    }
    bool take(char c) {
        skip();
        if (pos<source.size() && peek()==c) { ++pos; return true; }
        return false;
    }
    void require(char c) {
        if (!take(c)) fail(ConstantErrorCode::syntax,std::string("expected '")+c+"'",pos);
    }
    std::string identifier() {
        skip();
        auto start=pos;
        if (!alpha(peek())) fail(ConstantErrorCode::syntax,"expected identifier",pos);
        ++pos;
        while (alpha(peek()) || digit(peek())) ++pos;
        return std::string(source.substr(start,pos-start));
    }
    void append(std::string& out, char c, std::size_t at) {
        if (bytes>=options.max_bytes) fail(ConstantErrorCode::limit,"pointer byte limit exceeded",at);
        ++bytes;
        out.push_back(c);
    }
    void utf8(std::string& out, unsigned n, std::size_t at) {
        if (n>0x10ffff || (n>=0xd800 && n<=0xdfff)) invalid("invalid Unicode scalar",at);
        if (n<0x80) append(out,static_cast<char>(n),at);
        else if (n<0x800) {
            append(out,static_cast<char>(0xc0 | (n>>6)),at);
            append(out,static_cast<char>(0x80 | (n&63)),at);
        } else if (n<0x10000) {
            append(out,static_cast<char>(0xe0 | (n>>12)),at);
            append(out,static_cast<char>(0x80 | ((n>>6)&63)),at);
            append(out,static_cast<char>(0x80 | (n&63)),at);
        } else {
            append(out,static_cast<char>(0xf0 | (n>>18)),at);
            append(out,static_cast<char>(0x80 | ((n>>12)&63)),at);
            append(out,static_cast<char>(0x80 | ((n>>6)&63)),at);
            append(out,static_cast<char>(0x80 | (n&63)),at);
        }
    }
    unsigned hex_digits(unsigned count, std::size_t at) {
        unsigned n=0;
        for (unsigned i=0; i<count; ++i) {
            int h=hex(peek());
            if (h<0) invalid("incomplete hexadecimal escape",at);
            n=(n<<4)|static_cast<unsigned>(h);
            ++pos;
        }
        return n;
    }
    std::string quoted(bool data) {
        skip();
        auto start=pos;
        std::string out;
        if (data && peek()=='0' && pos+1<source.size() && source[pos+1]=='x') {
            pos+=2;
            if (peek()!='"') invalid("expected hexadecimal Data literal",start);
            ++pos;
            while (pos<source.size() && peek()!='"') {
                if (space(peek())) { ++pos; continue; }
                auto n=hex_digits(2,start);
                append(out,static_cast<char>(n),start);
            }
            if (peek()!='"') invalid("unterminated Data literal",start);
            ++pos;
            return out;
        }
        if (peek()!='"') invalid(data ? "expected Data literal" : "expected Text literal",start);
        ++pos;
        while (pos<source.size() && peek()!='"') {
            unsigned char c=static_cast<unsigned char>(source[pos++]);
            if (c=='\n' || c=='\r' || c==0) invalid("unescaped control character",pos-1);
            if (c!='\\') { append(out,static_cast<char>(c),start); continue; }
            if (pos==source.size()) invalid("incomplete escape",pos);
            char e=source[pos++];
            switch (e) {
            case 'n': append(out,'\n',start); break;
            case 'r': append(out,'\r',start); break;
            case 't': append(out,'\t',start); break;
            case 'b': append(out,'\b',start); break;
            case 'f': append(out,'\f',start); break;
            case 'v': append(out,'\v',start); break;
            case 'a': append(out,'\a',start); break;
            case '\\': case '"': case '\'': append(out,e,start); break;
            case 'x': append(out,static_cast<char>(hex_digits(2,start)),start); break;
            case 'u': utf8(out,hex_digits(4,start),start); break;
            case 'U': utf8(out,hex_digits(8,start),start); break;
            default:
                if (e<'0' || e>'7') invalid("unknown string escape",pos-1);
                unsigned n=static_cast<unsigned>(e-'0');
                for (int i=1; i<3 && peek()>='0' && peek()<='7'; ++i)
                    n=n*8+static_cast<unsigned>(source[pos++]-'0');
                if (n>255) invalid("octal escape exceeds byte range",start);
                append(out,static_cast<char>(n),start);
            }
        }
        if (peek()!='"') invalid("unterminated string",start);
        ++pos;
        return out;
    }
    ResolvedType resolve_type(const Type& t, std::size_t depth) const {
        if (depth>options.max_depth) fail(ConstantErrorCode::limit,"type depth exceeded",0);
        struct Builtin { std::string_view name; WireType kind; };
        static constexpr Builtin builtins[]={
            {"Void",WireType::void_},{"Bool",WireType::boolean},
            {"Int8",WireType::int8},{"Int16",WireType::int16},
            {"Int32",WireType::int32},{"Int64",WireType::int64},
            {"UInt8",WireType::uint8},{"UInt16",WireType::uint16},
            {"UInt32",WireType::uint32},{"UInt64",WireType::uint64},
            {"Float32",WireType::float32},{"Float64",WireType::float64},
            {"Text",WireType::text},{"Data",WireType::data}};
        if (t.name=="List") {
            if (t.arguments.size()!=1) fail(ConstantErrorCode::schema,"List requires one element type",0);
            return {WireType::list,{}, {resolve_type(t.arguments[0],depth+1)}};
        }
        if (!t.arguments.empty()) fail(ConstantErrorCode::unsupported_type,"generic types are unsupported",0);
        for (auto b:builtins) if (t.name==b.name) return {b.kind,{}, {}};
        for (const auto& s:layout.structures) if (s.name==t.name) return {WireType::structure,s.name,{}};
        for (const auto& e:layout.enumerations) if (e.name==t.name) return {WireType::enumeration,e.name,{}};
        fail(ConstantErrorCode::unknown_type,"unknown or imported type: "+t.name,0);
    }
    const StructureLayout& structure(const ResolvedType& t) const {
        for (const auto& s:layout.structures) if (s.name==t.declaration) return s;
        fail(ConstantErrorCode::schema,"missing structure layout: "+t.declaration,pos);
    }
    std::string_view atom() {
        skip();
        auto start=pos;
        while (pos<source.size() && !space(peek()) && peek()!=',' && peek()!=']' &&
               peek()!=')' && peek()!='#') ++pos;
        if (start==pos) fail(ConstantErrorCode::syntax,"expected scalar value",pos);
        return source.substr(start,pos-start);
    }
    std::uint64_t integer(std::string_view token, WireType kind, std::size_t at) const {
        unsigned width=0;
        bool signed_type=false;
        switch (kind) {
        case WireType::int8: width=8; signed_type=true; break;
        case WireType::int16: width=16; signed_type=true; break;
        case WireType::int32: width=32; signed_type=true; break;
        case WireType::int64: width=64; signed_type=true; break;
        case WireType::uint8: width=8; break;
        case WireType::uint16: width=16; break;
        case WireType::uint32: width=32; break;
        case WireType::uint64: width=64; break;
        default: invalid("expected integer type",at);
        }
        bool negative=false;
        if (!token.empty() && (token.front()=='-' || token.front()=='+')) {
            negative=token.front()=='-'; token.remove_prefix(1);
        }
        if (negative && !signed_type) invalid("negative unsigned integer",at);
        int base=10;
        if (token.size()>=2 && token[0]=='0' && (token[1]=='x' || token[1]=='X')) {
            base=16; token.remove_prefix(2);
        }
        std::uint64_t magnitude=0;
        auto r=std::from_chars(token.data(),token.data()+token.size(),magnitude,base);
        if (r.ec!=std::errc{} || r.ptr!=token.data()+token.size()) invalid("invalid or out-of-range integer",at);
        std::uint64_t mask=width==64 ? UINT64_MAX : (std::uint64_t{1}<<width)-1;
        std::uint64_t limit=signed_type ? (std::uint64_t{1}<<(width-1)) : mask;
        if (signed_type && !negative) --limit;
        if (magnitude>limit) invalid("integer outside declared type range",at);
        return (negative ? std::uint64_t{0}-magnitude : magnitude)&mask;
    }
    DefaultValue scalar(const ResolvedType& t) {
        skip();
        auto at=pos;
        auto token=atom();
        DefaultValue v;
        v.explicit_value=true;
        switch (t.kind) {
        case WireType::void_:
            if (token!="void") invalid("expected void",at);
            break;
        case WireType::boolean:
            if (token!="true" && token!="false") invalid("expected Bool",at);
            v.bits=token=="true";
            break;
        case WireType::enumeration: {
            auto e=std::find_if(layout.enumerations.begin(),layout.enumerations.end(),
                [&](const auto& x){ return x.name==t.declaration; });
            if (e==layout.enumerations.end()) fail(ConstantErrorCode::schema,"missing enumeration layout",at);
            auto item=std::find_if(e->enumerators.begin(),e->enumerators.end(),
                [&](const auto& x){ return x.name==token; });
            if (item==e->enumerators.end()) invalid("expected enumerant of "+t.declaration,at);
            v.bits=item->ordinal;
            v.text=item->name;
            break;
        }
        case WireType::float32: case WireType::float64: {
            double n=0;
            if (token=="inf" || token=="+inf") n=std::numeric_limits<double>::infinity();
            else if (token=="-inf") n=-std::numeric_limits<double>::infinity();
            else if (token=="nan") n=std::numeric_limits<double>::quiet_NaN();
            else {
                if (!token.empty() && token.front()=='+') token.remove_prefix(1);
                auto r=std::from_chars(token.data(),token.data()+token.size(),n,std::chars_format::general);
                if (r.ec!=std::errc{} || r.ptr!=token.data()+token.size() || !std::isfinite(n))
                    invalid("invalid floating-point literal",at);
            }
            if (t.kind==WireType::float32) {
                if (std::isfinite(n) && std::abs(n)>std::numeric_limits<float>::max())
                    invalid("Float32 overflow",at);
                v.bits=std::bit_cast<std::uint32_t>(static_cast<float>(n));
            } else v.bits=std::bit_cast<std::uint64_t>(n);
            break;
        }
        default: v.bits=integer(token,t.kind,at); break;
        }
        return v;
    }
    DefaultValue value(const ResolvedType& t, std::size_t depth) {
        skip();
        auto at=pos;
        if (depth>options.max_depth || values>=options.max_values)
            fail(ConstantErrorCode::limit,"pointer value depth or count exceeded",at);
        ++values;
        DefaultValue v;
        v.explicit_value=true;
        if (t.kind==WireType::text || t.kind==WireType::data) {
            v.text=quoted(t.kind==WireType::data);
            return v;
        }
        if (t.kind==WireType::list) {
            if (t.arguments.size()!=1) fail(ConstantErrorCode::schema,"invalid list layout",at);
            require('[');
            if (take(']')) return v;
            for (;;) {
                v.elements.push_back(value(t.arguments[0],depth+1));
                if (take(']')) return v;
                require(',');
                if (take(']')) return v;
            }
        }
        if (t.kind==WireType::structure) {
            const auto& s=structure(t);
            require('(');
            if (take(')')) return v;
            std::optional<std::uint16_t> union_member;
            for (;;) {
                skip();
                auto field_at=pos;
                auto name=identifier();
                auto f=std::find_if(s.fields.begin(),s.fields.end(),[&](const auto& x){ return x.name==name; });
                if (f==s.fields.end()) invalid("unknown field of "+s.name+": "+name,field_at);
                if (std::find(v.names.begin(),v.names.end(),name)!=v.names.end())
                    invalid("duplicate field: "+name,field_at);
                if (f->discriminant) {
                    if (union_member) invalid("multiple union members assigned",field_at);
                    union_member=f->discriminant;
                }
                require('=');
                v.elements.push_back(value(f->type,depth+1));
                v.names.push_back(std::move(name));
                if (take(')')) return v;
                require(',');
                if (take(')')) return v;
            }
        }
        return scalar(t);
    }
public:
    Resolver(const ConstantDeclaration& d, const LayoutDocument& l, PointerConstantOptions o)
        :declaration(d),layout(l),options(o),source(d.source_value) {}
    ResolvedPointerConstant run() {
        if (source.size()>options.max_source_bytes)
            fail(ConstantErrorCode::limit,"constant source byte limit exceeded",0);
        auto type=resolve_type(declaration.type,0);
        if (!type.is_pointer()) fail(ConstantErrorCode::unsupported_type,"expected Text, Data, List or struct",0);
        auto result=value(type,0);
        skip();
        if (pos!=source.size()) fail(ConstantErrorCode::syntax,"unexpected trailing expression",pos);
        return {std::move(type),std::move(result)};
    }
};
} // namespace

ConstantResult<ResolvedPointerConstant> resolve_pointer_constant(
    const ConstantDeclaration& constant, const LayoutDocument& layout,
    PointerConstantOptions options) {
    try {
        return Resolver(constant,layout,options).run();
    } catch (const Failure& e) {
        return std::unexpected(e.error);
    }
}

} // namespace cx::model::capnp::schema
