// SPDX-License-Identifier: Apache-2.0
#include "native_toml_parser.hpp"

using namespace cx::toml_native;
namespace {
NodeId find(const Tree& t,NodeId parent,std::string_view key) {
    if (parent==no_node) return no_node;
    const auto f=t.lookup(parent,key);
    return f.limit || f.entry==no_node ? no_node : t.entry(f.entry).value;
}
NodeId nth(const Tree& t,NodeId node,std::size_t index) {
    if (node==no_node || index>=t.node(node).child_count) return no_node;
    auto e=t.node(node).first_child;
    while (index--) e=t.entry(e).next;
    return t.entry(e).value;
}
bool text(const Tree& t,NodeId n,std::string_view s) {
    if (n==no_node || t.node(n).kind!=NodeKind::string) return false;
    const auto& v=t.node(n).text;return std::string_view(v.data(),v.size())==s;
}
bool integer(const Tree& t,NodeId n,std::int64_t v) {
    return n!=no_node && t.node(n).kind==NodeKind::integer && t.node(n).scalar.integer==v;
}
bool point(SourcePoint p,std::size_t b,std::size_t l,std::size_t c) {
    return p.byte==b && p.line==l && p.column==c;
}
bool success(std::string_view src,Tree& t) {
    ParseDiagnostic d;
    return parse_document(src,t,d) && d.code==ParseError::none && t.node_count()>0 &&
           t.node(0).kind==NodeKind::table && t.node(0).span.end.byte==src.size();
}
bool empty_and_values() {
    Tree t;
    if (!success("",t) || t.node_count()!=1 || t.node(0).child_count!=0) return false;
    if (!success("\xef\xbb\xbf # hi\r\n\t# again",t) ||
        t.node_count()!=1 || !point(t.node(0).span.begin,3,1,1)) return false;
    const std::string_view src="title=\"ok\" # comment\n"
        "physical.color='orange'\n"
        "physical.size=7\n"
        "\"a.b\"=true\n"
        "arr=[1, # comment\n {q='x'}, ['a',2],]\n"
        "date=1979-05-27 07:32:00Z\n"
        "flt=1.25\n";
    if (!success(src,t)) return false;
    const auto physical=find(t,0,"physical"),arr=find(t,0,"arr"),flag=find(t,0,"a.b");
    const auto date=find(t,0,"date"),flt=find(t,0,"flt");
    if (!text(t,find(t,0,"title"),"ok") || !text(t,find(t,physical,"color"),"orange") ||
        !integer(t,find(t,physical,"size"),7) || arr==no_node || t.node(arr).child_count!=3 ||
        !integer(t,nth(t,arr,0),1) || !text(t,find(t,nth(t,arr,1),"q"),"x") ||
        !text(t,nth(t,nth(t,arr,2),0),"a") || !integer(t,nth(t,nth(t,arr,2),1),2) ||
        flag==no_node || t.node(flag).kind!=NodeKind::boolean || !t.node(flag).scalar.boolean ||
        date==no_node || t.node(date).kind!=NodeKind::offset_date_time ||
        flt==no_node || t.node(flt).kind!=NodeKind::floating || t.node(flt).scalar.floating!=1.25)
        return false;
    const auto s=t.node(date).span;
    return src.substr(s.begin.byte,s.end.byte-s.begin.byte)=="1979-05-27 07:32:00Z";
}
bool table_headers() {
    Tree t;
    const std::string_view src="[a.b]\nx=1\n[a]\ny=2\n"
        "[a.c]\nz=3\n[fruit]\napple.color='red'\napple.taste.sweet=true\n"
        "[fruit.apple.texture]\nsmooth=true\n";
    if (!success(src,t)) return false;
    const auto a=find(t,0,"a"),fruit=find(t,0,"fruit"),apple=find(t,fruit,"apple");
    const auto texture=find(t,apple,"texture");
    return a!=no_node && t.node(a).table_origin==TableOrigin::explicit_header &&
           t.node(a).span.begin.byte==10 && t.node(a).span.end.byte==13 &&
           integer(t,find(t,find(t,a,"b"),"x"),1) && integer(t,find(t,a,"y"),2) &&
           integer(t,find(t,find(t,a,"c"),"z"),3) &&
           apple!=no_node && t.node(apple).table_origin==TableOrigin::dotted &&
           text(t,find(t,apple,"color"),"red") && texture!=no_node &&
           t.node(texture).table_origin==TableOrigin::explicit_header;
}
bool array_tables() {
    Tree t;
    const std::string_view src="[[fruits]]\nname='apple'\n[fruits.physical]\ncolor='red'\n"
        "[[fruits.varieties]]\nname='red delicious'\n[[fruits.varieties]]\nname='granny smith'\n"
        "[[fruits]]\nname='banana'\n[[fruits.varieties]]\nname='plantain'\n";
    if (!success(src,t)) return false;
    const auto fruits=find(t,0,"fruits"),a=nth(t,fruits,0),b=nth(t,fruits,1);
    const auto av=find(t,a,"varieties"),bv=find(t,b,"varieties");
    return fruits!=no_node && t.node(fruits).array_origin==ArrayOrigin::array_of_tables &&
           t.node(fruits).child_count==2 && text(t,find(t,a,"name"),"apple") &&
           text(t,find(t,b,"name"),"banana") && text(t,find(t,find(t,a,"physical"),"color"),"red") &&
           find(t,b,"physical")==no_node && av!=no_node && bv!=no_node &&
           t.node(av).child_count==2 && t.node(bv).child_count==1 &&
           text(t,find(t,nth(t,av,0),"name"),"red delicious") &&
           text(t,find(t,nth(t,av,1),"name"),"granny smith") &&
           text(t,find(t,nth(t,bv,0),"name"),"plantain");
}
bool original_spans() {
    Tree t;
    const std::string_view src="\xef\xbb\xbf" "\"caf\xc3\xa9\" = \"v\"\r\n[\"x.y\"]\r\nz=2 #keep\r\n";
    if (!success(src,t)) return false;
    const auto e=t.lookup(0,"caf\xc3\xa9").entry;
    const auto table=find(t,0,"x.y");
    if (e==no_node || table==no_node) return false;
    const auto k=t.entry(e).key_span, v=t.node(t.entry(e).value).span, h=t.node(table).span;
    const auto z=find(t,table,"z");
    return z!=no_node && point(k.begin,3,1,1) && point(k.end,10,1,7) &&
           point(v.begin,13,1,10) && point(v.end,16,1,13) &&
           point(h.begin,18,2,1) && point(h.end,25,2,8) &&
           point(t.node(z).span.begin,29,3,3) && point(t.node(z).span.end,30,3,4) &&
           src.substr(v.begin.byte,v.end.byte-v.begin.byte)=="\"v\"" &&
           src.substr(h.begin.byte,h.end.byte-h.begin.byte)=="[\"x.y\"]";
}
bool rejected(std::string_view src) {
    Tree t;ParseDiagnostic d;
    return !parse_document(src,t,d) && d.code!=ParseError::none && t.node_count()==0;
}
bool invalid_and_related() {
    Tree t;ParseDiagnostic d;
    if (!success("x=1",t) || parse_document("x=1\n\"x\"=2",t,d) ||
        d.code!=ParseError::duplicate_key || !d.has_related ||
        !point(d.point,4,2,1) || !point(d.related,0,1,1) || t.node_count()!=0)
        return false;
    return rejected("a 1") && rejected("a=\n") && rejected("a=1 b=2") &&
           rejected("[a") && rejected("[ [a]]") && rejected("[[a] ]") &&
           rejected("[a]\n[a]\n") && rejected("a.b=1\n[a]\n") &&
           rejected("a={b=1}\na.c=2") && rejected("a=[]\n[[a]]") &&
           rejected("a=[1 2]") && rejected("a={b=1,}") &&
           rejected("a=[1,,2]") && rejected("a={b={x=1},b.y=2}");
}
bool limits_and_scalar_error() {
    Tree t;ParseDiagnostic d;ParseLimits lim;
    lim.max_bytes=3;
    if (parse_document("long=1",t,d,lim) || d.code!=ParseError::resource_limit || t.node_count()!=0) return false;
    lim=ParseLimits{};lim.max_nodes=1;
    if (parse_document("x=1",t,d,lim) || d.code!=ParseError::resource_limit || t.node_count()!=0) return false;
    lim=ParseLimits{};lim.max_depth=2;
    if (parse_document("x=[[1]]",t,d,lim) || d.code!=ParseError::resource_limit || t.node_count()!=0) return false;
    if (parse_document("x=1979-05-27T07:32:60Z",t,d) || d.code!=ParseError::unsupported_scalar ||
        d.scalar!=ScalarStatus::unsupported || t.node_count()!=0) return false;
    return !parse_document("\xef\xbb\xbf\"caf\xc3\xa9\"=0x_",t,d) &&
           d.code==ParseError::invalid_scalar && d.scalar==ScalarStatus::invalid &&
           d.point.line==1 && d.point.byte>=11 && t.node_count()==0;
}
}
int main() {
    if (!empty_and_values()) return 1;
    if (!table_headers()) return 2;
    if (!array_tables()) return 3;
    if (!original_spans()) return 4;
    if (!invalid_and_related()) return 5;
    if (!limits_and_scalar_error()) return 6;
    return 42;
}
