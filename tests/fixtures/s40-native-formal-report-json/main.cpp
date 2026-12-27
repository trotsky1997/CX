// SPDX-License-Identifier: Apache-2.0
#include "formal_report_json.hpp"
#include <cstdio>
#include <string>
namespace fj=cx::formal_json;

static std::string_view view(const std::string& s){return std::string_view(s.data(),s.size());}
static bool refusal(fj::Document& d,std::string_view input,fj::Error error){
    return !d.parse(input)&&!d.valid()&&d.root()==fj::missing&&d.kind(0)==fj::Kind::invalid&&
        d.raw(0).empty()&&d.error()==error;
}
static bool syntax_tests(fj::Document& d) {
    const char* invalid[]={""," ","{","[","{}{}","[]x","{\"a\"}","{\"a\":}","{\"a\":1,}",
        "{\"a\":1 \"b\":2}","[1,]","[1 2]","[,]","truefalse","nullx","True","01","-01","-",
        "+1","1.","1e","1e-","1e+1x","\"\\v\"","\"\\u12\"","\"\\uD800\"",
        "\"\\uDC00\"","\"\\uD800\\u0041\"","\"\\u12x4\"","\"\\x20\"","\"a\nb\"",
        "\"\xc0\x80\"","\"\xe0\x80\x80\"","\"\xed\xa0\x80\"","\"\xf4\x90\x80\x80\"",
        "\"\xf0\x9f\"","\"\x80\"","\"\xc2" };
    for(std::size_t i=0;i<sizeof invalid/sizeof invalid[0];++i)
        if(!refusal(d,std::string_view(invalid[i]),fj::Error::syntax))return false;
    const char embedded[]={'"','a',0,'b','"'};
    if(!refusal(d,std::string_view(embedded,sizeof embedded),fj::Error::syntax))return false;
    if(!refusal(d,"{\"a\":1,\"\\u0061\":2}",fj::Error::duplicate_key)||
       !refusal(d,"{\"\\u0000\":1,\"\\u0000\":2}",fj::Error::duplicate_key)||
       !refusal(d,"{\"\xc3\xa9\":1,\"\\u00e9\":2}",fj::Error::duplicate_key)||
       !refusal(d,"{\"\\uD83D\\uDE00\":1,\"\xf0\x9f\x98\x80\":2}",fj::Error::duplicate_key)||
       !refusal(d,"{\"a/b\":1,\"a\\/b\":2}",fj::Error::duplicate_key))return false;
    return true;
}
static bool value_tests(fj::Document& d) {
    const char raw[]=" \t{\"a\\u0062\":[null,true,false,0,18446744073709551615,-0,1.25,2e+3,18446744073709551616],"
        "\"s\":\"x\\u0000\\\"\\\\\\/\\b\\f\\n\\r\\t\\uD83D\\uDE00\xc3\xa9\",\"nested\":{\"ab\":1},\"empty\":[]} \n";
    const auto input=std::string_view(raw,sizeof raw-1);
    if(!d.parse(input)||d.kind(d.root())!=fj::Kind::object||d.size(d.root())!=4||
       d.stats().tokens!=20||d.stats().indexed_children!=14||d.stats().object_members!=5||
       d.stats().max_depth!=2)return false;
    const auto root=d.root(),arr=d.field(root,"ab"),s=d.field(root,"s");
    if(arr==fj::missing||d.kind(arr)!=fj::Kind::array||d.size(arr)!=9||
       d.child(root,0)!=arr||d.child(root,1)!=s||d.field(root,"a")!=fj::missing||
       d.field(root,"missing")!=fj::missing||d.child(arr,9)!=fj::missing||
       d.kind(d.child(arr,0))!=fj::Kind::null_value||d.raw(d.child(arr,0))!="null")return false;
    bool b=false;if(!d.boolean(d.child(arr,1),b)||!b||!d.boolean(d.child(arr,2),b)||b)return false;
    std::uint64_t n=9;
    if(!d.unsigned_integer(d.child(arr,3),n)||n!=0||
       !d.unsigned_integer(d.child(arr,4),n)||n!=18446744073709551615ull)return false;
    for(unsigned i=5;i<9;++i)if(d.unsigned_integer(d.child(arr,i),n)||n!=18446744073709551615ull)return false;
    const char decoded[]={'x',0,'"','\\','/',8,12,10,13,9,
        static_cast<char>(0xf0),static_cast<char>(0x9f),static_cast<char>(0x98),static_cast<char>(0x80),
        static_cast<char>(0xc3),static_cast<char>(0xa9)};
    const auto expected=std::string_view(decoded,sizeof decoded);
    std::string value="original";
    if(!d.string(s,value)||view(value)!=expected||!d.text_is(s,expected)||
       d.text_is(s,"x")||d.string(arr,value)||view(value)!=expected)return false;
    const auto nested=d.field(root,"nested");
    if(!d.unsigned_integer(d.field(nested,"ab"),n)||n!=1||d.size(d.field(root,"empty"))!=0||
       d.raw(root).data()!=raw+2||d.raw(root).size()!=sizeof raw-5||
       d.raw(s).empty()||d.raw(s).data()<raw||d.raw(s).data()+d.raw(s).size()>raw+sizeof raw-1)return false;
    // Decoded NUL key is counted, not a C-string lookup.
    if(!d.parse("{\"\\u0000\":true,\"\":false}"))return false;
    const char nul[]={0};
    if(!d.boolean(d.field(d.root(),std::string_view(nul,1)),b)||!b||
       !d.boolean(d.field(d.root(),""),b)||b)return false;
    // Actual table collision: b/c have same initial bucket for root and
    // capacity4; exact identity distinguishes them and records 3 probes.
    if(!d.parse("{\"b\":1,\"c\":2}")||d.stats().key_probes!=3||
       !d.unsigned_integer(d.field(d.root(),"b"),n)||n!=1||
       !d.unsigned_integer(d.field(d.root(),"c"),n)||n!=2)return false;
    if(!d.parse("0")||d.stats().tokens!=1||d.kind(d.root())!=fj::Kind::number||
       d.field(d.root(),"b")!=fj::missing)return false;
    return true;
}
static bool limit_tests(fj::Document& d) {
    std::string nested;for(unsigned i=0;i<64;++i)nested.push_back('[');
    nested.push_back('0');for(unsigned i=0;i<64;++i)nested.push_back(']');
    if(!d.parse(view(nested))||d.stats().max_depth!=64||d.stats().tokens!=65)return false;
    nested.clear();for(unsigned i=0;i<65;++i)nested.push_back('[');
    nested.push_back('0');for(unsigned i=0;i<65;++i)nested.push_back(']');
    if(!refusal(d,view(nested),fj::Error::depth_limit)||d.stats().max_depth!=64)return false;
    // Distinct decoded keys all collide in initial bucket0 at capacity256;
    // no false duplicate equality, fail-closed actual 65th placement.
    const char* keys[]={"k9","k150","k939","k1262","k1270","k1508","k1576","k1608","k2584","k2697",
        "k2766","k3070","k3218","k3403","k3526","k3628","k4063","k4459","k4604","k4692",
        "k5062","k5118","k5169","k5264","k5870","k5908","k5939","k7031","k7109","k7224",
        "k7318","k7738","k7789","k7790","k7796","k7917","k8085","k8217","k8983","k9081",
        "k9157","k9212","k9361","k9576","k10077","k10121","k10173","k10522","k10563","k10812",
        "k11010","k11425","k11619","k11623","k12336","k12914","k13193","k13625","k13856","k14006",
        "k14215","k14664","k14763","k14943","k15113"};
    std::string collision="{";
    for(unsigned i=0;i<65;++i) {
        if(i)collision.push_back(',');
        collision.push_back('"');collision.append(keys[i]);collision.append("\":0");
    }
    collision.push_back('}');
    if(!refusal(d,view(collision),fj::Error::probe_limit)||d.stats().object_members!=65||
       d.stats().key_probes!=2144)return false;
    // Real sequential bounded allocations; do not fake an oversized view.
    {
        std::string too_large;too_large.reserve(fj::Document::max_bytes+1);
        too_large.resize(fj::Document::max_bytes+1,' ');
        if(!refusal(d,view(too_large),fj::Error::size_limit)||
           d.stats().input_bytes!=fj::Document::max_bytes+1||d.stats().tokens!=0)return false;
    }
    {
        std::string too_many;too_many.reserve(2*fj::Document::max_tokens+1);too_many.push_back('[');
        for(std::size_t i=0;i<fj::Document::max_tokens;++i){
            if(i)too_many.push_back(',');
            too_many.push_back('0');
        }
        too_many.push_back(']');
        if(!refusal(d,view(too_many),fj::Error::token_limit)||d.stats().tokens!=fj::Document::max_tokens)return false;
    }
    bool after=false;
    return d.parse("{\"after\":true}")&&d.boolean(d.field(d.root(),"after"),after)&&after;
}
static bool actual_report(const char* filename) {
    auto* file=std::fopen(filename,"rb");if(!file)return false;
    std::string bytes;char buffer[4096];bool okay=true;
    for(;;){
        const auto n=std::fread(buffer,1,sizeof buffer,file);
        if(n>fj::Document::max_bytes-bytes.size()){okay=false;break;}
        if(n)bytes.append(buffer,n);
        if(std::ferror(file)){okay=false;break;}
        if(std::feof(file))break;
        if(!n){okay=false;break;}
    }
    if(std::fclose(file)!=0||!okay)return false;
    fj::Document d;
    if(!d.parse(view(bytes)))return false;
    const auto root=d.root(),sources=d.field(root,"sources"),sites=d.field(root,"siteObservations");
    bool b=false;std::uint64_t n=0;
    // These are actual previously retained Program observations. This test
    // validates decoded path/schema/count/field access, not proof admission.
    const auto control=d.field(root,"normalCallerScalarControl");
    const auto proof=d.field(root,"formalProof"),obligations=d.field(proof,"obligations");
    const auto first=d.child(obligations,0),last=d.child(obligations,9);
    if(!d.text_is(d.field(proof,"schema"),"cxc.native-formal-observation.v1")||
       !d.text_is(d.field(proof,"scope"),"native.expected.normal-caller.v1")||
       !d.text_is(d.field(proof,"status"),"observed")||
       !d.boolean(d.field(proof,"finalAdmission"),b)||b||d.size(obligations)!=10||
       !d.text_is(d.field(first,"id"),"source-normal-handoff-effects")||
       !d.text_is(d.field(first,"state"),"observed")||d.kind(d.field(first,"reason"))!=fj::Kind::null_value||
       !d.text_is(d.field(last,"id"),"final-strict-admission")||
       !d.text_is(d.field(last,"state"),"pending")||
       !d.text_is(d.field(last,"reason"),"ordinary-observation-only"))return false;
    if(!d.text_is(d.field(root,"schema"),"cxc.lowir-program-facts.v1")||
       !d.boolean(d.field(root,"ok"),b)||!b||!d.boolean(d.field(root,"complete"),b)||b||
       d.size(sources)!=2||d.size(sites)!=2||d.kind(d.child(sources,0))!=fj::Kind::string||
       d.kind(d.child(sources,1))!=fj::Kind::string||
       !d.boolean(d.field(control,"observed"),b)||!b||
       !d.unsigned_integer(d.field(control,"hypotheses"),n)||n!=1024||
       d.raw(root).data()!=bytes.data()||d.stats().tokens<100||d.stats().max_depth<3||
       d.stats().key_probes<d.stats().object_members)return false;
    // Borrow ends before the local source owner is destroyed.
    return d.parse("null")&&d.kind(d.root())==fj::Kind::null_value;
}
int main(int argc,char** argv){
    if(argc!=2)return 1;
    fj::Document d;
    if(!syntax_tests(d))return 2;
    if(!value_tests(d))return 3;
    if(!limit_tests(d))return 4;
    if(!actual_report(argv[1]))return 5;
    return 42;
}
