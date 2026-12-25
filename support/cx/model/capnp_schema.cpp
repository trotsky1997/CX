// SPDX-License-Identifier: Apache-2.0
#include "capnp_schema.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <limits>
#include <map>
#include <set>
#include <utility>

namespace cx::model::capnp::schema {
namespace {
struct Token { std::string text; Location loc; enum { word, number, string_lit, symbol, end } kind; };
class Parser {
    std::string_view s; ParseLimits lim; std::size_t p=0,line=1,col=1,count=0;
    std::vector<Token> ts; std::size_t i=0;
    std::optional<Error> failure;
    Error err(Location l,std::string m){return {l,std::move(m)};}
    void advance(){if(s[p++]=='\n'){++line;col=1;}else ++col;}
    bool fail(Location l,std::string m){failure=Error{l,std::move(m)};return false;}
    bool lex(){
        while(p<s.size()){
            if(std::isspace((unsigned char)s[p])){advance();continue;}
            if(s[p]=='#'){while(p<s.size()&&s[p]!='\n')advance();continue;}
            if(s[p]=='/'&&p+1<s.size()&&s[p+1]=='/'){while(p<s.size()&&s[p]!='\n')advance();continue;}
            if(s[p]=='/'&&p+1<s.size()&&s[p+1]=='*'){auto l=Location{p,line,col};advance();advance();while(p+1<s.size()&&!(s[p]=='*'&&s[p+1]=='/'))advance();if(p+1==s.size())return fail(l,"unterminated comment");advance();advance();continue;}
            Location l{p,line,col};std::size_t b=p;unsigned char c=s[p];
            if(std::isalpha(c)||c=='_'){advance();while(p<s.size()&&(std::isalnum((unsigned char)s[p])||s[p]=='_'))advance();ts.push_back({std::string(s.substr(b,p-b)),l,Token::word});}
            else if(std::isdigit(c)){advance();while(p<s.size()&&std::isalnum((unsigned char)s[p]))advance();ts.push_back({std::string(s.substr(b,p-b)),l,Token::number});}
            else if(c=='"'){advance();bool closed=false;while(p<s.size()){if(s[p]=='\\'){advance();if(p<s.size())advance();}else if(s[p]=='"'){advance();closed=true;break;}else advance();}if(!closed)return fail(l,"unterminated string literal");ts.push_back({std::string(s.substr(b,p-b)),l,Token::string_lit});}
            else{advance();if(c=='='&&p<s.size()&&s[p]=='=')advance();ts.push_back({std::string(s.substr(b,p-b)),l,Token::symbol});}
            if(++count>lim.max_tokens)return fail(l,"token limit exceeded");
        }
        ts.push_back({"",{p,line,col},Token::end});return true;
    }
    const Token& t(std::size_t n=0)const{return ts[std::min(i+n,ts.size()-1)];}
    bool take(std::string_view x){if(t().text==x){++i;return true;}return false;}
    bool need(std::string_view x){if(take(x))return true;return fail(t().loc,"expected '"+std::string(x)+"'");}
    bool ident(std::string& out){if(t().kind!=Token::word)return fail(t().loc,"expected identifier");out=t().text;++i;return true;}
    bool qualified(std::string& out){if(!ident(out))return false;while(take(".")){out+='.';std::string n;if(!ident(n))return false;out+=n;}return true;}
    bool number(std::uint64_t& v){if(t().kind!=Token::number)return fail(t().loc,"expected numeric ID or ordinal");try{std::size_t z=0;v=std::stoull(t().text,&z,0);if(z!=t().text.size())return fail(t().loc,"invalid number");}catch(...){return fail(t().loc,"number out of range");}++i;return true;}
    bool id(std::uint64_t& v){return need("@")&&number(v);}
    bool decimal_ordinal(std::uint64_t& value) {
        if (!need("@")) return false;
        if (t().kind != Token::number) return fail(t().loc, "expected decimal ordinal");
        const auto& text = t().text;
        auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value, 10);
        if (ec != std::errc{} || end != text.data() + text.size())
            return fail(t().loc, "invalid decimal ordinal");
        ++i;
        return true;
    }
    template<class T> bool type(T& x,unsigned d){if(d>lim.max_depth)return fail(t().loc,"type nesting limit exceeded");if(!qualified(x.name))return false;if(take("(")||take("<")){const std::string close=ts[i-1].text=="("?")":">";if(t().text==close)return fail(t().loc,"generic argument list cannot be empty");do{T a;if(!type(a,d+1))return false;x.arguments.push_back(std::move(a));}while(take(","));if(!need(close))return false;}return true;}
    bool expression(std::string& out,std::string_view stop) {
        const auto b=i;
        std::vector<std::string> closing;
        while(t().kind!=Token::end) {
            if(closing.empty()&&(t().text==stop||(stop==";"&&t().text=="$"))) break;
            if(t().text=="("||t().text=="[") closing.push_back(t().text=="("?")":"]");
            else if(t().text==")"||t().text=="]") {
                if(closing.empty()||closing.back()!=t().text)
                    return fail(t().loc,"unmatched delimiter in expression");
                closing.pop_back();
            }
            if(closing.size()>lim.max_depth) return fail(t().loc,"expression depth limit exceeded");
            ++i;
        }
        if(i==b) return fail(t().loc,"expected expression");
        if(!closing.empty()) return fail(t().loc,"unterminated expression");
        out=join(b,i);
        return true;
    }
    std::string join(std::size_t b,std::size_t e){
        std::string result;
        for(;b<e;++b){
            if(!result.empty()){
                const auto& previous=ts[b-1];
                const auto& current=ts[b];
                // Keep distinct word/number tokens separated when whitespace
                // or a comment occurred between them. A joined numeric
                // expression must not turn two tokens into one literal.
                const bool number_boundary=current.kind==Token::number &&
                    (previous.kind==Token::word || previous.kind==Token::number) &&
                    previous.loc.offset + previous.text.size() < current.loc.offset;
                if(current.kind==Token::word || number_boundary) result+=' ';
            }
            result+=ts[b].text;
        }
        return result;
    }
    bool apps(std::vector<AnnotationApplication>& a,AnnotationTarget target){while(take("$")){Location l=ts[i-1].loc;AnnotationApplication x;if(!qualified(x.name))return false;x.location=l;if(take("(")){
            const auto argument_begin = ts[i-1].loc.offset + 1;
            if(take(")"))return fail(t().loc,"annotation argument cannot be empty");
            if(t().text==",")return fail(t().loc,"annotation argument cannot begin with a comma");
            std::string parsed_expression;
            if(!expression(parsed_expression,")"))return false;
            const auto argument_end = t().loc.offset;
            if(!need(")"))return false;
            x.expression = std::string(s.substr(argument_begin, argument_end - argument_begin));
        }a.push_back(std::move(x));if(a.size()>lim.max_annotations)return fail(l,"annotation limit exceeded");}(void)target;return true;}
    bool field(Declaration& d, std::set<unsigned>& ord, std::set<std::string>& names, bool in_union) {
        Field f;
        f.location=t().loc;
        std::uint64_t o;
        if(!ident(f.name)||!decimal_ordinal(o)) return false;
        if(o>65535||!ord.insert(static_cast<unsigned>(o)).second)
            return fail(f.location,"invalid or duplicate ordinal");
        if(!names.insert(f.name).second) return fail(f.location,"duplicate field name");
        f.ordinal=static_cast<std::uint16_t>(o);
        f.union_member=in_union;
        if(!need(":")||!type(f.type,0)) return false;
        if(take("=")) {
            std::string v;
            if(!expression(v,";")) return false;
            f.default_expression=std::move(v);
        }
        if(!apps(f.annotations,AnnotationTarget::field)||!need(";")) return false;
        d.fields.push_back(std::move(f));
        return true;
    }
    bool parameters(std::vector<interface_model::Parameter>& out) {
        if(!need("(")) return false;
        if(take(")")) return true;
        std::set<std::string> seen;
        do {
            interface_model::Parameter parameter;
            const auto loc=t().loc;
            parameter.location={loc.offset,loc.line,loc.column};
            if(!ident(parameter.name)||!need(":")||!type(parameter.type,0)) return false;
            if(!seen.insert(parameter.name).second)
                return fail(loc,"duplicate parameter name");
            out.push_back(std::move(parameter));
        } while(take(","));
        return need(")");
    }
    bool interface_body(Declaration& d) {
        std::set<std::string> names;
        std::set<unsigned> ordinals;
        while(t().kind!=Token::end && t().text!="}") {
            interface_model::Method method;
            const auto loc=t().loc;
            method.location={loc.offset,loc.line,loc.column};
            std::uint64_t ordinal;
            if(!ident(method.name)||!decimal_ordinal(ordinal)) return false;
            if(ordinal>65535||!ordinals.insert(static_cast<unsigned>(ordinal)).second)
                return fail(loc,"invalid or duplicate method ordinal");
            if(!names.insert(method.name).second) return fail(loc,"duplicate method name");
            method.ordinal=static_cast<std::uint16_t>(ordinal);
            if(!parameters(method.parameters)||!need("-")||!need(">")||
               !parameters(method.results)||!need(";")) return false;
            d.interface_methods.push_back(std::move(method));
        }
        return need("}");
    }
    bool decl(Declaration& d,unsigned depth) {
        if(depth>lim.max_depth) return fail(t().loc,"declaration nesting limit exceeded");
        d.location=t().loc;
        const auto k=t().text;
        ++i;
        d.kind=k=="struct"?Kind::structure:k=="enum"?Kind::enumeration:Kind::interface_type;
        if(!ident(d.name)) return false;
        if(d.kind!=Kind::enumeration&&take("(")) {
            std::set<std::string> seen;
            if(t().text==")") return fail(t().loc,"generic parameter list cannot be empty");
            do {
                std::string n;
                if(!ident(n)) return false;
                if(!seen.insert(n).second) return fail(t().loc,"duplicate generic parameter");
                d.generic_parameters.push_back(std::move(n));
            } while(take(","));
            if(!need(")")) return false;
        }
        if(t().text=="@") {
            std::uint64_t v;
            if(!id(v)) return false;
            d.id=v;
        }
        if(d.kind==Kind::interface_type&&take("extends")) {
            if(!need("(")) return false;
            std::set<std::string> seen;
            do {
                std::string n;
                if(!qualified(n)) return false;
                if(!seen.insert(n).second) return fail(t().loc,"duplicate base interface");
                d.interface_extends.push_back(std::move(n));
            } while(take(","));
            if(!need(")")) return false;
        }
        const auto target=d.kind==Kind::structure?AnnotationTarget::structure:
            d.kind==Kind::enumeration?AnnotationTarget::enumeration:AnnotationTarget::interface_type;
        if(!apps(d.annotations,target)||!need("{")) return false;
        if(d.kind==Kind::interface_type) return interface_body(d);
        std::set<unsigned> ord;
        std::set<std::string> names;
        bool have_union=false;
        while(t().kind!=Token::end && t().text!="}") {
            if(t().text=="struct"||t().text=="enum"||t().text=="interface") {
                Declaration n;
                if(!decl(n,depth+1)) return false;
                d.nested.push_back(std::move(n));
                continue;
            }
            if(d.kind==Kind::structure&&t().text=="union"&&t(1).text=="{") {
                if(have_union) return fail(t().loc,"duplicate unnamed union");
                have_union=true;
                i+=2;
                const auto first=d.fields.size();
                while(t().kind!=Token::end && t().text!="}")
                    if(!field(d,ord,names,true)) return false;
                if(!need("}")) return false;
                if(d.fields.size()-first<2) return fail(t().loc,"union requires at least two fields");
                continue;
            }
            if(d.kind==Kind::structure) {
                if(!field(d,ord,names,false)) return false;
                continue;
            }
            Enumerator e;
            e.location=t().loc;
            std::uint64_t o;
            if(!ident(e.name)||!decimal_ordinal(o)) return false;
            if(o>65535||!ord.insert(static_cast<unsigned>(o)).second)
                return fail(e.location,"invalid or duplicate ordinal");
            if(!names.insert(e.name).second) return fail(e.location,"duplicate enumerator name");
            e.ordinal=static_cast<std::uint16_t>(o);
            if(!apps(e.annotations,AnnotationTarget::enumerator)||!need(";")) return false;
            d.enumerators.push_back(std::move(e));
        }
        return need("}");
    }
    bool annotation(AnnotationDeclaration& a){a.location=ts[i-1].loc;if(!ident(a.name)||!id(a.id)||!need("("))return false;std::set<AnnotationTarget> seen;do{std::string x;if(!ident(x))return false;AnnotationTarget q;if(x=="file")q=AnnotationTarget::file;else if(x=="struct")q=AnnotationTarget::structure;else if(x=="field")q=AnnotationTarget::field;else if(x=="enum")q=AnnotationTarget::enumeration;else if(x=="enumerant")q=AnnotationTarget::enumerator;else if(x=="interface")q=AnnotationTarget::interface_type;else return fail(t().loc,"unsupported annotation target");if(!seen.insert(q).second)return fail(t().loc,"duplicate annotation target");a.targets.push_back(q);}while(take(","));if(!need(")")||!need(":")||!type(a.value_type,0)||!need(";"))return false;return true;}
    // Resolve locally declared annotation targets after the full source has
    // been parsed, including declarations appearing after an application.
    bool validate_annotation_targets(const Document& doc) {
        std::map<std::string, const AnnotationDeclaration*> local;
        for (const auto& decl : doc.annotation_declarations)
            if (!local.emplace(decl.name, &decl).second)
                return fail(decl.location, "duplicate annotation declaration: " + decl.name);
        auto applications = [&](const auto& apps, AnnotationTarget target) {
            for (const auto& app : apps) {
                auto found = local.find(app.name);
                if (found == local.end()) continue; // unresolved references retain source metadata
                const auto& targets = found->second->targets;
                if (std::find(targets.begin(), targets.end(), target) == targets.end())
                    return fail(app.location, "annotation target not declared: " + app.name);
            }
            return true;
        };
        if (!applications(doc.annotations, AnnotationTarget::file)) return false;
        auto visit = [&](auto&& self, const Declaration& decl) -> bool {
            const auto target = decl.kind == Kind::structure ? AnnotationTarget::structure :
                decl.kind == Kind::enumeration ? AnnotationTarget::enumeration : AnnotationTarget::interface_type;
            if (!applications(decl.annotations, target)) return false;
            for (const auto& field : decl.fields)
                if (!applications(field.annotations, AnnotationTarget::field)) return false;
            for (const auto& member : decl.enumerators)
                if (!applications(member.annotations, AnnotationTarget::enumerator)) return false;
            for (const auto& child : decl.nested)
                if (!self(self, child)) return false;
            return true;
        };
        for (const auto& decl : doc.declarations)
            if (!visit(visit, decl)) return false;
        return true;
    }
public:
    Parser(std::string_view x,ParseLimits z):s(x),lim(z){}
    std::expected<Document,Error> run(){if(s.size()>lim.max_bytes)return std::unexpected(Error{{},"source byte limit exceeded"});if(!lex())return std::unexpected(*failure);Document d;bool have_id=false;while(t().kind!=Token::end){if(take("@")){if(have_id)return std::unexpected(err(t().loc,"duplicate file ID"));d.file_id_location=ts[i-1].loc;if(!number(d.file_id)||!need(";"))return std::unexpected(*failure);have_id=true;}else if(take("using")){Location l=ts[i-1].loc;std::string a;if(!ident(a)||!need("=")||!take("import")||t().kind!=Token::string_lit)return std::unexpected(err(t().loc,"expected using alias = import string"));std::string pth=t().text.substr(1,t().text.size()-2);++i;if(!need(";"))return std::unexpected(*failure);d.imports.push_back({a,pth,l});}else if(take("annotation")){AnnotationDeclaration a;if(!annotation(a))return std::unexpected(*failure);d.annotation_declarations.push_back(std::move(a));}else if(t().text=="struct"||t().text=="enum"||t().text=="interface"){Declaration x;if(!decl(x,0))return std::unexpected(*failure);d.declarations.push_back(std::move(x));}else if(t().text=="$"){if(!apps(d.annotations,AnnotationTarget::file)||!need(";"))return std::unexpected(*failure);}else return std::unexpected(err(t().loc,"unsupported or misplaced declaration"));}if(!have_id)return std::unexpected(err({0,1,1},"missing file ID"));if(!validate_annotation_targets(d))return std::unexpected(*failure);return d;}
};
}
std::expected<Document,Error> parse(std::string_view source,ParseLimits limits){return Parser(source,limits).run();}
} // namespace cx::model::capnp::schema
