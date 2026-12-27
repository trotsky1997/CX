// SPDX-License-Identifier: Apache-2.0
#include "native_toml_tree.hpp"
#include <utility>

using namespace cx::toml_native;
namespace {
SourceSpan span(std::size_t a,std::size_t b) { return {{a,1,a+1},{b,1,b+1}}; }
void part(std::vector<KeyPart>& out,std::string_view text,std::size_t at) {
    KeyPart p;
    if (!text.empty()) p.text.append(text.data(),text.size());
    p.span=span(at,at+text.size());
    out.push_back(std::move(p));
}
std::vector<KeyPart> key(std::string_view text,std::size_t at) {
    std::vector<KeyPart> path;part(path,text,at);return path;
}
std::vector<KeyPart> pair(std::string_view x,std::string_view y,std::size_t at) {
    auto path=key(x,at);part(path,y,at+x.size()+1);return path;
}
NodeId find(const Tree& t,NodeId parent,std::string_view name) {
    const auto r=t.lookup(parent,name);
    return r.limit || r.entry==no_node ? no_node : t.entry(r.entry).value;
}
NodeId number(Tree& t,std::int64_t n,std::size_t at) {
    const auto id=t.add(NodeKind::integer,span(at,at+1));
    if (id!=no_node) {
        t.node(id).scalar.status=ScalarStatus::valid;
        t.node(id).scalar.integer=n;
    }
    return id;
}
bool duplicate_and_order() {
    Tree t;
    if (t.add(NodeKind::table,span(0,99))!=0) return false;
    const auto n=number(t,7,10),m=number(t,9,20),q=number(t,11,31);
    if (t.put_key(0,key("z",2),n).code!=ParseError::none ||
        t.put_key(0,key("",5),m).code!=ParseError::none) return false;
    const auto clash=t.put_key(0,key("z",30),q);
    if (clash.code!=ParseError::duplicate_key || !clash.has_related || clash.related.byte!=2 ||
        clash.point.byte!=30 || t.node(0).child_count!=2 || find(t,0,"z")!=n ||
        find(t,0,"")!=m || t.node(n).scalar.integer!=7) return false;
    const auto first=t.node(0).first_child;
    const auto second=t.entry(first).next;
    return t.entry(first).key_span.begin.byte==2 && t.entry(first).value==n &&
           second==t.node(0).last_child && t.entry(second).key.empty() &&
           t.entry(second).key_span.begin.byte==5 && t.entry(second).next==no_node &&
           t.node(n).span.begin.byte==10 && t.node(n).span.end.byte==11;
}
bool implicit_headers() {
    Tree t;t.add(NodeKind::table,span(0,99));
    const auto b=t.header(pair("a","b",1),false,span(0,5));
    if (b.issue.code!=ParseError::none) return false;
    const auto a=find(t,0,"a");
    if (a==no_node || t.node(a).table_origin!=TableOrigin::implicit_header ||
        t.node(b.table).table_origin!=TableOrigin::explicit_header) return false;
    const auto promoted=t.header(key("a",11),false,span(10,13));
    if (promoted.issue.code!=ParseError::none || promoted.table!=a ||
        t.node(a).span.begin.byte!=10 || t.node(a).span.end.byte!=13 ||
        find(t,a,"b")!=b.table) return false;
    const auto duplicate=t.header(key("a",21),false,span(20,23));
    return duplicate.issue.code==ParseError::table_conflict && duplicate.issue.has_related &&
           duplicate.issue.related.byte==10 && t.entry(t.lookup(0,"a").entry).key_span.begin.byte==1;
}
bool dotted_and_conflicts() {
    Tree t;t.add(NodeKind::table,span(0,99));
    const auto n=number(t,1,10),m=number(t,2,20);
    if (t.put_key(0,pair("a","b",2),n).code!=ParseError::none ||
        t.put_key(0,pair("a","c",12),m).code!=ParseError::none) return false;
    const auto a=find(t,0,"a");
    if (a==no_node || t.node(a).table_origin!=TableOrigin::dotted ||
        find(t,a,"b")!=n || find(t,a,"c")!=m) return false;
    if (t.header(key("a",25),false,span(24,28)).issue.code!=ParseError::table_conflict) return false;
    const auto child=t.header(pair("a","d",31),false,span(30,36));
    if (child.issue.code!=ParseError::none || find(t,a,"d")!=child.table) return false;
    const auto scalar_conflict=t.header(pair("a","b",41),false,span(40,46));
    auto nested=pair("a","d",50);
    part(nested,"x",54);
    const auto explicit_conflict=t.put_key(0,nested,number(t,3,57));
    return scalar_conflict.issue.code==ParseError::table_conflict &&
           explicit_conflict.code==ParseError::table_conflict;
}
bool inline_seal() {
    Tree t;t.add(NodeKind::table,span(0,99));
    const auto in=t.add(NodeKind::table,span(5,35));
    t.node(in).table_origin=TableOrigin::inline_table;
    if (t.put_key(in,pair("a","b",6),number(t,1,10)).code!=ParseError::none ||
        t.put_key(in,pair("a","c",12),number(t,2,16)).code!=ParseError::none) return false;
    const auto nest=t.add(NodeKind::table,span(20,25));
    t.node(nest).table_origin=TableOrigin::inline_table;
    if (t.put_key(nest,key("x",21),number(t,3,23)).code!=ParseError::none ||
        t.put_key(in,key("nested",17),nest).code!=ParseError::none) return false;
    const auto nested_fail=t.put_key(in,pair("nested","y",27),number(t,4,34));
    if (nested_fail.code!=ParseError::table_conflict || !nested_fail.has_related ||
        nested_fail.related.byte!=20) return false;
    if (t.put_key(0,key("sealed",1),in).code!=ParseError::none) return false;
    return t.put_key(0,pair("sealed","z",40),number(t,5,49)).code==ParseError::table_conflict &&
           t.header(pair("sealed","z",51),false,span(50,60)).issue.code==ParseError::table_conflict &&
           t.node(in).span.begin.byte==5 && t.node(in).span.end.byte==35;
}
bool aot_latest() {
    Tree t;t.add(NodeKind::table,span(0,140));
    const auto first=t.header(key("fruit",2),true,span(0,9));
    const auto physical=t.header(pair("fruit","physical",11),false,span(10,26));
    const auto variety1=t.header(pair("fruit","varieties",29),true,span(27,45));
    const auto variety2=t.header(pair("fruit","varieties",48),true,span(46,64));
    const auto second=t.header(key("fruit",67),true,span(65,74));
    const auto other=t.header(pair("fruit","varieties",77),true,span(75,93));
    if (first.issue.code!=ParseError::none || physical.issue.code!=ParseError::none ||
        variety1.issue.code!=ParseError::none || variety2.issue.code!=ParseError::none ||
        second.issue.code!=ParseError::none || other.issue.code!=ParseError::none) return false;
    const auto fruit=find(t,0,"fruit"),vs1=find(t,first.table,"varieties"),vs2=find(t,second.table,"varieties");
    if (fruit==no_node || vs1==no_node || vs2==no_node || vs1==vs2 ||
        t.node(fruit).array_origin!=ArrayOrigin::array_of_tables || t.node(fruit).child_count!=2 ||
        t.node(vs1).child_count!=2 || t.node(vs2).child_count!=1 ||
        find(t,first.table,"physical")!=physical.table || find(t,second.table,"physical")!=no_node) return false;
    if (t.entry(t.node(fruit).first_child).value!=first.table ||
        t.entry(t.node(fruit).last_child).value!=second.table ||
        t.entry(t.node(vs1).first_child).value!=variety1.table ||
        t.entry(t.node(vs1).last_child).value!=variety2.table ||
        t.entry(t.node(vs2).first_child).value!=other.table) return false;
    if (t.header(key("fruit",96),false,span(95,102)).issue.code!=ParseError::table_conflict) return false;
    const auto arr=t.add(NodeKind::array,span(110,112));
    return t.put_key(0,key("fixed",103),arr).code==ParseError::none &&
           t.header(key("fixed",115),true,span(113,122)).issue.code==ParseError::table_conflict;
}
bool limits_and_collision() {
    ParseLimits small;small.max_nodes=2;
    Tree n(small);n.add(NodeKind::table,span(0,9));
    const auto value=number(n,1,4);
    if (value==no_node || n.add(NodeKind::string,span(6,8))!=no_node ||
        n.put_key(0,key("x",1),value).code!=ParseError::none) return false;
    ParseLimits depth;depth.max_depth=2;
    Tree t(depth);t.add(NodeKind::table,span(0,20));
    const auto arr=t.add(NodeKind::array,span(2,19));
    const auto inner=t.add(NodeKind::array,span(4,17));
    const auto v=number(t,3,6);
    if (!t.append_array(inner,v) || !t.append_array(arr,inner)) return false;
    const auto bound=t.put_key(0,key("x",0),arr);
    if (bound.code!=ParseError::resource_limit || t.node(0).child_count!=0 ||
        t.node(arr).parent!=no_node) return false;
    ParseLimits probe;probe.max_key_probes=1;
    Tree c(probe);c.add(NodeKind::table,span(0,20));
    const auto a=number(c,1,3),q=number(c,2,8);
    if (c.put_key(0,key("a",1),a).code!=ParseError::none) return false;
    const auto collision=c.put_key(0,key("q",5),q); // a/q same initial bucket for root
    return collision.code==ParseError::resource_limit && collision.point.byte==5 &&
           !collision.has_related && c.lookup(0,"q").limit && find(c,0,"a")==a &&
           c.node(0).child_count==1 && c.node(q).parent==no_node;
}
bool growth_and_counted_keys() {
    Tree t;t.add(NodeKind::table,span(0,10000));
    for (unsigned i=0;i<257;++i) {
        char raw[2]={static_cast<char>('a'+i/26),static_cast<char>('a'+i%26)};
        const auto n=number(t,i,i*5+2);
        if (n==no_node || t.put_key(0,key(std::string_view(raw,2),i*5),n).code!=ParseError::none)
            return false;
    }
    const char zero[]={'a','\0','b'};
    const auto z=number(t,1000,2000);
    if (t.put_key(0,key(std::string_view(zero,3),1996),z).code!=ParseError::none) return false;
    auto entry=t.node(0).first_child;
    for (unsigned i=0;i<257;++i) {
        const char raw[2]={static_cast<char>('a'+i/26),static_cast<char>('a'+i%26)};
        const auto lookup=t.lookup(0,std::string_view(raw,2));
        if (lookup.limit || lookup.entry!=entry || t.node(t.entry(entry).value).scalar.integer!=i ||
            t.entry(entry).key_span.begin.byte!=i*5) return false;
        entry=t.entry(entry).next;
    }
    return entry==t.node(0).last_child && t.entry(entry).value==z &&
           find(t,0,std::string_view(zero,3))==z && t.entry(entry).next==no_node &&
           t.node_count()==259 && t.entry_count()==258 && t.node(0).height==1;
}
}
int main() {
    if (!duplicate_and_order()) return 1;
    if (!implicit_headers()) return 2;
    if (!dotted_and_conflicts()) return 3;
    if (!inline_seal()) return 4;
    if (!aot_latest()) return 5;
    if (!limits_and_collision()) return 6;
    if (!growth_and_counted_keys()) return 7;
    return 42;
}
