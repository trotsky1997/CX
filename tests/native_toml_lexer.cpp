// SPDX-License-Identifier: Apache-2.0
#include "native_toml_lexer.hpp"

using namespace cx::toml_native;
namespace {
bool pos(SourcePoint p,std::size_t byte,std::size_t line,std::size_t col) {
    return p.byte==byte && p.line==line && p.column==col;
}
bool take(Lexer& lexer,LexToken& token,LexMode mode,LexKind kind,std::string_view source,
          std::string_view raw,std::string_view decoded={}) {
    if (!lexer.next(mode,token) || token.kind!=kind || token.error!=LexError::none) return false;
    const auto begin=token.span.begin.byte, end=token.span.end.byte;
    if (begin>end || end>source.size()) return false;
    return source.substr(begin,end-begin)==raw &&
           std::string_view(token.decoded.data(),token.decoded.size())==decoded;
}
bool one(std::string_view source,std::string_view decoded,LexMode mode=LexMode::value) {
    Lexer lexer(source);LexToken token;
    return take(lexer,token,mode,LexKind::string,source,source,decoded) &&
           take(lexer,token,mode,LexKind::end,source,{});
}
bool delimiters_and_spans() {
    const std::string_view source="\xef\xbb\xbf" "x .\"y\" = [1.5, 1979-05-27 07:32:00Z] #note\r\n";
    Lexer lexer(source);LexToken t;
    if (lexer.bom_bytes()!=3 || !take(lexer,t,LexMode::key,LexKind::bare_key,source,"x","x") ||
        !pos(t.span.begin,3,1,1) || !pos(t.span.end,4,1,2)) return false;
    const auto k=LexMode::key,v=LexMode::value;
    return take(lexer,t,k,LexKind::horizontal,source," ") &&
           take(lexer,t,k,LexKind::dot,source,".") &&
           take(lexer,t,k,LexKind::string,source,"\"y\"","y") &&
           take(lexer,t,k,LexKind::horizontal,source," ") &&
           take(lexer,t,k,LexKind::equal,source,"=") &&
           take(lexer,t,v,LexKind::horizontal,source," ") &&
           take(lexer,t,v,LexKind::square_open,source,"[") &&
           take(lexer,t,v,LexKind::scalar,source,"1.5") &&
           take(lexer,t,v,LexKind::comma,source,",") &&
           take(lexer,t,v,LexKind::horizontal,source," ") &&
           take(lexer,t,v,LexKind::scalar,source,"1979-05-27 07:32:00Z") &&
           take(lexer,t,v,LexKind::square_close,source,"]") &&
           take(lexer,t,v,LexKind::horizontal,source," ") &&
           take(lexer,t,v,LexKind::comment,source,"#note") &&
           take(lexer,t,v,LexKind::newline,source,"\r\n") &&
           t.span.end.line==2 && t.span.end.column==1 &&
           take(lexer,t,k,LexKind::end,source,{}) && t.span.end.byte==source.size();
}
bool basic_literal_and_keys() {
    const char escaped[]="\b\t\n\f\r\"\\\0\xc2\xa2\xe2\x82\xac\xf0\x9f\x98\x80";
    if (!one("\"\\b\\t\\n\\f\\r\\\"\\\\\\u0000\\u00A2\\u20AC\\U0001F600\"",
             std::string_view(escaped,sizeof(escaped)-1))) return false;
    if (!one("'a\\b#c\t'","a\\b#c\t") || !one("\"\"","",LexMode::key) ||
        !one("''","",LexMode::key) || !one("\"x.y\"","x.y",LexMode::key) ||
        !one("'a.b'","a.b",LexMode::key) || !one("\"a\t\xe2\x82\xac\"","a\t\xe2\x82\xac")) return false;
    const std::string_view src="abc_12-XY.123";
    Lexer lexer(src);LexToken t;
    return take(lexer,t,LexMode::key,LexKind::bare_key,src,"abc_12-XY","abc_12-XY") &&
           take(lexer,t,LexMode::key,LexKind::dot,src,".") &&
           take(lexer,t,LexMode::key,LexKind::bare_key,src,"123","123") &&
           take(lexer,t,LexMode::key,LexKind::end,src,{});
}
bool multiline_modes() {
    return one("\"\"\"\r\nalpha\r\nbeta\\ \t\r\n \t\n gamma\"\"\"\"\"","alpha\nbetagamma\"\"") &&
           one("\"\"\"a\"\"b\"\"\"","a\"\"b") &&
           one("\"\"\"a\\\n \t b\"\"\"","ab") &&
           one("\"\"\"\"\"\"","") &&
           one("'''\r\none\\n\r\ntwo''''","one\\n\ntwo'") &&
           one("'''a''b'''","a''b") &&
           one("''''''","");
}
bool date_boundaries() {
    const std::string_view src="1979-05-27 #a\n1979-05-27\t07:32:00\n1979-05-27  07:32:00\n"
                               "1979-05-27 07:32:00\n0x_\n.5";
    Lexer l(src);LexToken t;const auto v=LexMode::value;
    return take(l,t,v,LexKind::scalar,src,"1979-05-27") &&
           take(l,t,v,LexKind::horizontal,src," ") &&
           take(l,t,v,LexKind::comment,src,"#a") &&
           take(l,t,v,LexKind::newline,src,"\n") &&
           take(l,t,v,LexKind::scalar,src,"1979-05-27") &&
           take(l,t,v,LexKind::horizontal,src,"\t") &&
           take(l,t,v,LexKind::scalar,src,"07:32:00") &&
           take(l,t,v,LexKind::newline,src,"\n") &&
           take(l,t,v,LexKind::scalar,src,"1979-05-27") &&
           take(l,t,v,LexKind::horizontal,src,"  ") &&
           take(l,t,v,LexKind::scalar,src,"07:32:00") &&
           take(l,t,v,LexKind::newline,src,"\n") &&
           take(l,t,v,LexKind::scalar,src,"1979-05-27 07:32:00") &&
           take(l,t,v,LexKind::newline,src,"\n") &&
           take(l,t,v,LexKind::scalar,src,"0x_") &&
           take(l,t,v,LexKind::newline,src,"\n") &&
           take(l,t,v,LexKind::scalar,src,".5") &&
           take(l,t,v,LexKind::end,src,{});
}
bool error(std::string_view source,LexError code,std::size_t byte,LexMode mode=LexMode::value) {
    Lexer lexer(source);LexToken t;
    if (lexer.next(mode,t) || t.kind!=LexKind::error || t.error!=code ||
        t.error_point.byte!=byte || !t.decoded.empty()) return false;
    return !lexer.next(mode,t) && t.kind==LexKind::error && t.error==code &&
           t.error_point.byte==byte && t.span.begin.byte==byte && t.span.end.byte==byte && t.decoded.empty();
}
bool invalid_strings() {
    return error("\"a\\q\"",LexError::invalid_escape,3) &&
           error("\"\\uD800\"",LexError::invalid_unicode_escape,2) &&
           error("\"\\U00110000\"",LexError::invalid_unicode_escape,2) &&
           error("\"\\u01\"",LexError::invalid_unicode_escape,5) &&
           error("\"\\u0X00\"",LexError::invalid_unicode_escape,4) &&
           error("\"a\nb\"",LexError::newline_in_string,2) &&
           error("'a\r\nb'",LexError::newline_in_string,2) &&
           error("\"abc",LexError::unterminated_string,4) &&
           error("\"\"\"abc",LexError::unterminated_string,6) &&
           error("\"\"\"a\\ x\"\"\"",LexError::invalid_escape,6) &&
           error("\"\"\"a\"\"\"\"\"\"",LexError::quote_run,9) &&
           error("\"\"\"a\"\"\"",LexError::multiline_key,2,LexMode::key) &&
           error("'''a'''",LexError::multiline_key,2,LexMode::key) &&
           error(std::string_view("\"a\0b\"",5),LexError::raw_control,2) &&
           error("'a\x7f'",LexError::raw_control,2) &&
           error("\"\xed\xa0\x80\"",LexError::invalid_utf8,1);
}
bool comments_and_points() {
    const std::string_view source="#\t\xef\xbb\xbf\r\n\"\xc2\xa2\".key";
    Lexer l(source);LexToken t;const auto k=LexMode::key;
    if (!take(l,t,k,LexKind::comment,source,"#\t\xef\xbb\xbf") ||
        !pos(t.span.begin,0,1,1) || !pos(t.span.end,5,1,4) ||
        !take(l,t,k,LexKind::newline,source,"\r\n") ||
        !pos(t.span.end,7,2,1) ||
        !take(l,t,k,LexKind::string,source,"\"\xc2\xa2\"","\xc2\xa2") ||
        !pos(t.span.begin,7,2,1) || !pos(t.span.end,11,2,4) ||
        !take(l,t,k,LexKind::dot,source,".") ||
        !take(l,t,k,LexKind::bare_key,source,"key","key")) return false;
    return error(std::string_view("#a\0",3),LexError::raw_control,2) &&
           error("#a\x7f",LexError::raw_control,2) &&
           error("#\xc2",LexError::invalid_utf8,1) &&
           error("\r",LexError::lone_cr,0) &&
           error(std::string_view("\0",1),LexError::raw_control,0) &&
           error("@",LexError::invalid_key,0,LexMode::key);
}
bool inline_punctuation() {
    const std::string_view src="{a=1,b={}}";
    Lexer l(src);LexToken t;const auto k=LexMode::key,v=LexMode::value;
    return take(l,t,v,LexKind::brace_open,src,"{") &&
           take(l,t,k,LexKind::bare_key,src,"a","a") &&
           take(l,t,k,LexKind::equal,src,"=") &&
           take(l,t,v,LexKind::scalar,src,"1") &&
           take(l,t,v,LexKind::comma,src,",") &&
           take(l,t,k,LexKind::bare_key,src,"b","b") &&
           take(l,t,k,LexKind::equal,src,"=") &&
           take(l,t,v,LexKind::brace_open,src,"{") &&
           take(l,t,v,LexKind::brace_close,src,"}") &&
           take(l,t,v,LexKind::brace_close,src,"}") &&
           take(l,t,v,LexKind::end,src,{});
}
}
int main() {
    if (!delimiters_and_spans()) return 1;
    if (!basic_literal_and_keys()) return 2;
    if (!multiline_modes()) return 3;
    if (!date_boundaries()) return 4;
    if (!invalid_strings()) return 5;
    if (!comments_and_points()) return 6;
    if (!inline_punctuation()) return 7;
    return 42;
}
