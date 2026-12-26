// SPDX-License-Identifier: Apache-2.0
#include <cx/model/bounded_json.hpp>

using namespace cx;

static bool put(JsonWire& wire,const char* source) noexcept {
    wire.clear();
    for(int i=0;source[i];++i)
        if(!wire.try_append(static_cast<unsigned char>(source[i])))return false;
    return true;
}
static bool equal(const JsonWire& wire,const char* expected) noexcept {
    int i=0;
    while(expected[i]) {
        unsigned int got=256u;
        if(!wire.try_read(i,got)||got!=static_cast<unsigned char>(expected[i]))return false;
        ++i;
    }
    return wire.size()==i;
}
static bool retained(const ModelArena& arena,ModelHandle root) noexcept {
    ModelKind kind;
    return arena.node_count()==10&&arena.text_bytes()==40&&
        arena.kind(root,kind)==ModelStatus::ok&&kind==ModelKind::object;
}
static bool rejected(JsonWire& wire,ModelArena& arena,ModelHandle root,
                     const char* text,JsonParseStatus status,int offset) noexcept {
    JsonParseResult r;
    return put(wire,text)&&parse_json(wire,arena,r)==status&&r.status==status&&r.error_offset==offset&&
           r.bytes_examined<=wire.size()&&r.consumed_bytes<=r.bytes_examined&&retained(arena,root);
}
int main() {
    const char* source=" { \"name\" : \"A\\u0000\\uD83D\\uDE03\\u00e9\", \"items\" : "
                       "[true,false,null,-12.50e+2,{\"x\":\"\\\\\\\"\\/\\b\\f\\n\\r\\t\"}],"
                       " \"raw\":\"\xc3\xa9\" } ";
    const char* canonical="{\"name\":\"A\\u0000\xf0\x9f\x98\x83\xc3\xa9\","
                          "\"items\":[true,false,null,-12.50e+2,{\"x\":\"\\\\\\\"/\\b\\f\\n\\r\\t\"}],"
                          "\"raw\":\"\xc3\xa9\"}";
    JsonWire wire,encoded;
    ModelArena arena;
    JsonParseResult p;
    JsonSerializeResult s;
    if(!put(wire,source)||parse_json(wire,arena,p)!=JsonParseStatus::ok)return 1;
    if(p.status!=JsonParseStatus::ok||p.error_offset!=-1||p.source_bytes!=118||p.source_bytes!=wire.size()||
       p.bytes_examined!=wire.size()||p.consumed_bytes!=wire.size()||p.nodes!=10||
       p.strings!=7||p.keys!=4||p.escape_sequences!=12||p.unicode_units!=4||
       p.max_depth!=3||p.text_bytes!=40||arena.node_count()!=10||arena.text_bytes()!=40)return 2;
    ModelHandle root;
    if(arena.root(root)!=ModelStatus::ok||!retained(arena,root))return 3;
    if(serialize_json(arena,encoded,s)!=JsonSerializeStatus::ok||!equal(encoded,canonical))return 4;
    if(s.bytes_written!=95||s.bytes_written!=encoded.size()||s.nodes!=10||s.strings!=7||s.keys!=4||
       s.escape_sequences!=8||s.max_depth!=3||s.text_bytes!=40)return 5;

    // Canonical bytes are produced from owned model, not the original source.
    // Reparse the actual emitted wire (including its raw multibyte scalars).
    ModelArena second;
    if(parse_json(encoded,second,p)!=JsonParseStatus::ok||
       p.bytes_examined!=encoded.size()||p.nodes!=10||p.text_bytes!=40||
       p.escape_sequences!=8||p.unicode_units!=1)return 6;
    JsonWire roundtrip;
    if(serialize_json(second,roundtrip,s)!=JsonSerializeStatus::ok||!equal(roundtrip,canonical))return 7;

    if(!rejected(wire,arena,root,"",JsonParseStatus::truncated,0))return 8;
    if(!rejected(wire,arena,root,"{",JsonParseStatus::truncated,1))return 9;
    if(!rejected(wire,arena,root,"{\"a\":1,}",JsonParseStatus::malformed,7))return 10;
    if(!rejected(wire,arena,root,"{\"a\":1,\"\\u0061\":2}",JsonParseStatus::duplicate_key,7))return 11;
    if(!rejected(wire,arena,root,"[01]",JsonParseStatus::invalid_number,1))return 12;
    if(!rejected(wire,arena,root,"[1e+]",JsonParseStatus::invalid_number,1))return 13;
    if(!rejected(wire,arena,root,"true x",JsonParseStatus::trailing_input,5))return 14;
    if(!rejected(wire,arena,root,"\"\\uD800x\"",JsonParseStatus::invalid_escape,7))return 15;
    if(!rejected(wire,arena,root,"\"\\uDC00\"",JsonParseStatus::invalid_escape,1))return 16;
    if(!rejected(wire,arena,root,"\"\\q\"",JsonParseStatus::invalid_escape,2))return 17;
    if(!rejected(wire,arena,root,"\"\\u12G4\"",JsonParseStatus::invalid_escape,5))return 18;
    if(!rejected(wire,arena,root,"\"a\nb\"",JsonParseStatus::malformed,2))return 19;
    if(!rejected(wire,arena,root,"\"\xc0\xaf\"",JsonParseStatus::invalid_utf8,1))return 20;
    if(!rejected(wire,arena,root,"\"\xe2\x28\xa1\"",JsonParseStatus::invalid_utf8,2))return 21;
    if(!rejected(wire,arena,root,"\"\xf0\x9f",JsonParseStatus::invalid_utf8,3))return 22;
    if(!rejected(wire,arena,root,"{\"é\":null,\"\\u00e9\":false}",JsonParseStatus::duplicate_key,11))return 23;
    if(!rejected(wire,arena,root,"{\"a\" 1}",JsonParseStatus::malformed,5))return 24;
    if(!rejected(wire,arena,root,"[1,]",JsonParseStatus::malformed,3))return 25;

    wire.clear();if(!wire.try_append(34u))return 26;
    for(int i=0;i<65;++i)if(!wire.try_append(97u))return 27;
    if(!wire.try_append(34u)||parse_json(wire,arena,p)!=JsonParseStatus::capacity||
       p.error_offset!=65||!retained(arena,root))return 28;
    wire.clear();
    for(int i=0;i<33;++i)if(!wire.try_append(49u))return 29;
    if(parse_json(wire,arena,p)!=JsonParseStatus::capacity||p.error_offset!=32||!retained(arena,root))return 30;
    if(serialize_json(arena,roundtrip,s)!=JsonSerializeStatus::ok||!equal(roundtrip,canonical))return 31;

    ModelArena shallow;
    if(!shallow.try_set_limits(5,32,0)||!put(wire,"[]")||
       parse_json(wire,shallow,p)!=JsonParseStatus::ok||p.max_depth!=0)return 32;
    ModelHandle shallow_root;ModelKind kind;
    if(shallow.root(shallow_root)!=ModelStatus::ok||!put(wire,"[0]")||
       parse_json(wire,shallow,p)!=JsonParseStatus::depth_limit||p.error_offset!=1||
       shallow.kind(shallow_root,kind)!=ModelStatus::ok||kind!=ModelKind::array)return 33;
    ModelArena small;ModelHandle small_root;
    if(!small.try_set_limits(2,3,8)||!put(wire,"true")||
       parse_json(wire,small,p)!=JsonParseStatus::ok||small.root(small_root)!=ModelStatus::ok)return 34;
    if(!put(wire,"[1,2]")||parse_json(wire,small,p)!=JsonParseStatus::capacity||
       p.error_offset!=3||small.kind(small_root,kind)!=ModelStatus::ok||kind!=ModelKind::boolean)return 35;
    if(!put(wire,"{\"ab\":\"cd\"}")||parse_json(wire,small,p)!=JsonParseStatus::capacity||
       p.error_offset!=6||small.kind(small_root,kind)!=ModelStatus::ok||kind!=ModelKind::boolean)return 36;

    JsonWire tiny;
    if(!tiny.try_set_capacity(3)||!put(tiny,"old")||
       serialize_json(arena,tiny,s)!=JsonSerializeStatus::capacity||s.bytes_written!=3||!equal(tiny,"old"))return 37;
    ModelArena empty;
    if(serialize_json(empty,tiny,s)!=JsonSerializeStatus::invalid_model||!equal(tiny,"old"))return 38;
    if(!put(wire," -0.125e-03 ")||parse_json(wire,second,p)!=JsonParseStatus::ok||
       serialize_json(second,roundtrip,s)!=JsonSerializeStatus::ok||!equal(roundtrip,"-0.125e-03"))return 39;
    wire.clear();
    for(int i=0;i<508;++i)if(!wire.try_append(32u))return 40;
    if(!wire.try_append(110u)||!wire.try_append(117u)||!wire.try_append(108u)||!wire.try_append(108u)||
       wire.try_append(32u)||wire.size()!=512||parse_json(wire,second,p)!=JsonParseStatus::ok||
       p.bytes_examined!=512||p.consumed_bytes!=512||p.nodes!=1||p.max_depth!=0||
       serialize_json(second,roundtrip,s)!=JsonSerializeStatus::ok||!equal(roundtrip,"null"))return 41;
    return 42;
}
