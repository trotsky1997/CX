// SPDX-License-Identifier: Apache-2.0
#include "native_toml_parser_internal.hpp"
using namespace cx::toml_native;

namespace {
unsigned checks = 0;
NodeId parse(std::string_view s, Tree& tree, ParseDiagnostic& diagnostic, ParseLimits limits = {}) {
    Reader r(s, limits);
    if (!r.advance(LexMode::value) || !r.skip_horizontal(LexMode::value)) {
        diagnostic = r.diagnostic;
        return no_node;
    }
    const auto id = parse_value(r, tree, 0);
    if (id != no_node && (!r.advance(LexMode::value) || !r.skip_horizontal(LexMode::value) ||
                          r.token.kind != LexKind::end)) {
        if (r.diagnostic.code == ParseError::none)
            r.fail(ParseError::expected_line_end, r.token.span.begin);
        diagnostic = r.diagnostic;
        return no_node;
    }
    diagnostic = r.diagnostic;
    return id;
}
NodeId child(const Tree& t, NodeId id, unsigned position) {
    const auto& node = t.node(id);
    if (position >= node.child_count) return no_node;
    auto entry = node.first_child;
    while (position--) entry = t.entry(entry).next;
    return t.entry(entry).value;
}
NodeId key(const Tree& t, NodeId id, std::string_view text) {
    const auto found = t.lookup(id, text);
    if (found.limit || found.entry == no_node) return no_node;
    return t.entry(found.entry).value;
}
bool spelling(const Tree& t, NodeId id, std::string_view source, std::string_view expected) {
    const auto span = t.node(id).span;
    return span.begin.byte <= span.end.byte && span.end.byte <= source.size() &&
        source.substr(span.begin.byte, span.end.byte - span.begin.byte) == expected;
}
bool mixed() {
    constexpr std::string_view src = "[7, -0.0, true, \"a\\u0062\", 1979-05-27 07:32:00Z, [1,# x\r\n2,], {a.b=1,a.c=false},]";
    Tree t; ParseDiagnostic diag;
    const auto id = parse(src, t, diag); ++checks;
    if (id == no_node || diag.code != ParseError::none || t.node(id).kind != NodeKind::array ||
        t.node(id).array_origin != ArrayOrigin::ordinary || t.node(id).child_count != 7 ||
        !spelling(t,id,src,src)) return false;
    const auto i=child(t,id,0), f=child(t,id,1), b=child(t,id,2), s=child(t,id,3),
               dt=child(t,id,4), a=child(t,id,5), in=child(t,id,6);
    std::uint64_t bits=0; __builtin_memcpy(&bits,&t.node(f).scalar.floating,sizeof bits);
    const auto nested=key(t,in,"a");
    if (nested==no_node) return false;
    return t.node(i).kind==NodeKind::integer && t.node(i).scalar.integer==7 &&
        t.node(f).kind==NodeKind::floating && t.node(f).scalar.floatingFinite && bits==0x8000000000000000ULL &&
        t.node(b).kind==NodeKind::boolean && t.node(b).scalar.boolean &&
        t.node(s).kind==NodeKind::string && t.node(s).text=="ab" && spelling(t,s,src,"\"a\\u0062\"") &&
        t.node(dt).kind==NodeKind::offset_date_time && spelling(t,dt,src,"1979-05-27 07:32:00Z") &&
        t.node(a).child_count==2 && t.node(child(t,a,1)).scalar.integer==2 &&
        t.node(child(t,a,1)).span.begin.line==2 && spelling(t,a,src,"[1,# x\r\n2,]") &&
        t.node(in).table_origin==TableOrigin::inline_table && t.node(nested).table_origin==TableOrigin::dotted &&
        t.node(key(t,nested,"b")).scalar.integer==1 && !t.node(key(t,nested,"c")).scalar.boolean &&
        spelling(t,in,src,"{a.b=1,a.c=false}");
}
bool owning_string() {
    char bytes[]={'"','x','\\','u','0','0','0','0','y','"'};
    Tree t;ParseDiagnostic diag;
    const auto id=parse(std::string_view(bytes,sizeof bytes),t,diag);++checks;
    if (id==no_node || t.node(id).kind!=NodeKind::string || t.node(id).text.size()!=3) return false;
    for (unsigned i=0;i<sizeof bytes;++i) bytes[i]='?';
    return t.node(id).text[0]=='x' && t.node(id).text[1]==0 && t.node(id).text[2]=='y' &&
        t.node(id).span.begin.byte==0 && t.node(id).span.end.byte==sizeof bytes;
}
bool nested_newlines() {
    constexpr std::string_view src="{ x=[1,\n2], y=\"\"\"a\nb\"\"\" }";
    Tree t;ParseDiagnostic diag;const auto id=parse(src,t,diag);++checks;
    if (id==no_node || t.node(id).kind!=NodeKind::table || t.node(id).child_count!=2) return false;
    const auto x=key(t,id,"x"),y=key(t,id,"y");
    return x!=no_node && y!=no_node && t.node(x).kind==NodeKind::array &&
        t.node(x).child_count==2 && t.node(y).text=="a\nb" && spelling(t,y,src,"\"\"\"a\nb\"\"\"") &&
        t.node(id).span.end.line==3;
}
bool good(std::string_view s,NodeKind kind,unsigned count) {
    Tree t;ParseDiagnostic diag;const auto id=parse(s,t,diag);++checks;
    return id!=no_node && diag.code==ParseError::none && t.node(id).kind==kind &&
        t.node(id).child_count==count && spelling(t,id,s,s);
}
bool bad(std::string_view s,ParseError code,ParseLimits limits={}) {
    Tree t(limits);ParseDiagnostic diag;const auto id=parse(s,t,diag,limits);++checks;
    return id==no_node && diag.code==code && diag.point.byte<=s.size();
}
bool duplicate() {
    constexpr std::string_view src="{\"a\"=1,\"\\u0061\"=2}";
    Tree t;ParseDiagnostic diag;const auto id=parse(src,t,diag);++checks;
    return id==no_node && diag.code==ParseError::duplicate_key && diag.has_related &&
        diag.related.byte==1 && diag.point.byte==7;
}
bool scalar_error() {
    Tree t;ParseDiagnostic diag;const auto id=parse("[1_]",t,diag);++checks;
    return id==no_node && diag.code==ParseError::invalid_scalar &&
        diag.scalar==ScalarStatus::invalid && diag.point.byte==2 && diag.point.line==1 && diag.point.column==3;
}
}
int main() {
    if (!mixed() || !owning_string() || !nested_newlines() || !duplicate() || !scalar_error()) return 1;
    if (!good("[]",NodeKind::array,0) || !good("[1,]",NodeKind::array,1) ||
        !good("[1,# last\n]",NodeKind::array,1) || !good("[[1],{}]",NodeKind::array,2) ||
        !good("{}",NodeKind::table,0) || !good("{a.b=1,a.c=2}",NodeKind::table,1) ||
        !good("{\"\"=true}",NodeKind::table,1) || !good("1979-05-27",NodeKind::local_date,0) ||
        !good("07:32:00.123456",NodeKind::local_time,0) || !good("1979-05-27t07:32:00",NodeKind::local_date_time,0) ||
        !good("inf",NodeKind::floating,0)) return 2;

    if (!bad("[,1]",ParseError::expected_value) || !bad("[1,,]",ParseError::expected_value) ||
        !bad("[1 2]",ParseError::expected_comma_or_close) || !bad("[1",ParseError::expected_comma_or_close) ||
        !bad("{a=1,}",ParseError::expected_key) || !bad("{a=1 b=2}",ParseError::expected_comma_or_close) ||
        !bad("{a 1}",ParseError::expected_equal) || !bad("{a=\n1}",ParseError::inline_newline) ||
        !bad("{a=1,\n b=2}",ParseError::inline_newline) || !bad("{# c\n}",ParseError::inline_newline) ||
        !bad("{a=1 # c\n}",ParseError::inline_newline) || !bad("{a={b=1},a.c=2}",ParseError::table_conflict) ||
        !bad("{a=1,a.b=2}",ParseError::table_conflict) || !bad("{a=[],a.b=2}",ParseError::table_conflict) ||
        !bad("{a.b=1,a.b=2}",ParseError::duplicate_key) || !bad("{a.b=1,a=2}",ParseError::duplicate_key) ||
        !bad("[\"unterminated",ParseError::lexical) || !bad("[09]",ParseError::invalid_scalar) ||
        !bad("[1e309]",ParseError::unsupported_scalar)) return 3;
    ParseLimits nodes;nodes.max_nodes=1;
    ParseLimits depth;depth.max_depth=1;
    if (!bad("[1]",ParseError::resource_limit,nodes) ||
        !bad("[[1]]",ParseError::resource_limit,depth)) return 4;
    return checks==37 ? 42 : 5;
}
