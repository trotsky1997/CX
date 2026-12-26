#include <cx/model/model_arena.hpp>
#include <cx/model/bounded_json.hpp>
#include <cx/model/bounded_schema.hpp>

static bool literal(cx::ByteBuffer& out,const char* text) {
    out.clear();
    for(int i=0;text[i];++i)
        if(!out.try_append(static_cast<unsigned>(static_cast<unsigned char>(text[i]))))return false;
    return true;
}
static bool equal_bytes(const cx::ByteBuffer& a,const char* text,int n) {
    if(a.size()!=n)return false;
    for(int i=0;i<n;++i) {
        unsigned got=0;
        if(!a.try_read(i,got)||got!=static_cast<unsigned>(static_cast<unsigned char>(text[i])))return false;
    }
    return true;
}
static bool wire_append(cx::JsonWire& wire,const char* text) {
    for(int i=0;text[i];++i)
        if(!wire.try_append(static_cast<unsigned>(static_cast<unsigned char>(text[i]))))return false;
    return true;
}
static bool wire_load(cx::JsonWire& wire,const char* text) {
    wire.clear();return wire_append(wire,text);
}
static bool same_wire(const cx::JsonWire& a,const cx::JsonWire& b) {
    if(a.size()!=b.size())return false;
    for(int i=0;i<a.size();++i) {
        unsigned x=0,y=0;
        if(!a.try_read(i,x)||!b.try_read(i,y)||x!=y)return false;
    }
    return true;
}

static bool dataset(cx::JsonWire& wire,int round) {
    if(!wire_load(wire,"{\"devices\":[{\"id\":1,\"enabled\":true,\"label\":\"A\"},{\"id\":2.0,\"enabled\":false,\"label\":\"B\\n\"},{\"id\":3e0,\"enabled\":true,\"label\":\"\\uD83D\\uDE42\"},{\"id\":4,\"enabled\":false,\"label\":\"\\u0000\"},{\"id\":5,\"enabled\":true,\"label\":\"C\\\\D\"},{\"id\":6,\"enabled\":false,\"label\":\"E\\tF\"},{\"id\":7,\"enabled\":true,\"label\":\"\\u20ac\"},{\"id\":8,\"enabled\":false,\"label\":\"Z\"}],\"limit\":") ||
       !wire.try_append(52) || !wire.try_append(static_cast<unsigned>(50+round)))return false;
    return wire_append(wire,",\"name\":\"unit\"}");
}

static bool add_field(cx::Schema& schema,int owner,const char* name,int rule) {
    cx::ByteBuffer key;
    return literal(key,name)&&schema.add_field(owner,key,rule,true);
}
static int schema_for_dataset(cx::Schema& schema) {
    int integer=schema.add_integer(1,8);
    int flag=schema.add_bool();
    int string=schema.add_string_bytes(1,16);
    int record=schema.add_object();
    if(integer<0 || flag<0 || string<0 || record<0 ||
       !add_field(schema,record,"id",integer) || !add_field(schema,record,"enabled",flag) ||
       !add_field(schema,record,"label",string))return -1;
    int array=schema.add_array(record,8,8);
    int limit=schema.add_integer(0,100);
    int root=schema.add_object();
    if(array<0 || limit<0 || root<0 || !add_field(schema,root,"devices",array) ||
       !add_field(schema,root,"limit",limit) || !add_field(schema,root,"name",string))return -1;
    return root;
}
static bool find(const cx::ModelArena& model,cx::ModelHandle owner,const char* name,cx::ModelHandle& out) {
    cx::ByteBuffer key;
    return literal(key,name)&&model.find(owner,key,out)==cx::ModelStatus::ok;
}
static bool check_values(const cx::ModelArena& model,int round) {
    if(model.node_count()!=36 || model.text_bytes()!=164 || model.max_depth()!=3)return false;
    cx::ModelHandle root,devices,limit,name;
    if(model.root(root)!=cx::ModelStatus::ok || !find(model,root,"devices",devices) ||
       !find(model,root,"limit",limit) || !find(model,root,"name",name))return false;
    int count=0,value=0;
    if(model.size(root,count)!=cx::ModelStatus::ok || count!=3 ||
       model.size(devices,count)!=cx::ModelStatus::ok || count!=8 ||
       model.integer(limit,value)!=cx::ModelStatus::ok || value!=42+round)return false;
    cx::ByteBuffer text;
    if(model.string(name,text)!=cx::ModelStatus::ok || !equal_bytes(text,"unit",4))return false;
    const int lengths[8]{1,2,4,1,3,3,3,1};
    const char* labels[8]{"A","B\n","\xf0\x9f\x99\x82","\0","C\\D","E\tF","\xe2\x82\xac","Z"};
    const char* lexemes[8]{"1","2.0","3e0","4","5","6","7","8"};
    for(int i=0;i<8;++i) {
        cx::ModelHandle row,id,flag,label;
        bool enabled=false;
        if(model.child_at(devices,i,row)!=cx::ModelStatus::ok ||
           model.size(row,count)!=cx::ModelStatus::ok || count!=3 ||
           !find(model,row,"id",id) || !find(model,row,"enabled",flag) || !find(model,row,"label",label) ||
           model.integer(id,value)!=cx::ModelStatus::ok || value!=i+1 ||
           model.boolean(flag,enabled)!=cx::ModelStatus::ok || enabled!=(i%2==0) ||
           model.string(label,text)!=cx::ModelStatus::ok || !equal_bytes(text,labels[i],lengths[i]))return false;
        if(model.number_text(id,text)!=cx::ModelStatus::ok || !equal_bytes(text,lexemes[i],(i==1||i==2)?3:1))return false;
    }
    return true;
}

static bool schema_counts(cx::SchemaValidationResult const& result) {
    return result.valid() && result.node_checks==36 && result.integer_checks==9 &&
        result.string_checks==9 && result.container_checks==10 &&
        result.child_probes==35 && result.child_edges==35 && result.key_reads==27 &&
        result.field_checks==54 && result.key_byte_checks==128 && result.required_checks==27 &&
        result.max_depth_reached==3 && result.work_steps==370;
}
static bool dataset_work() {
    cx::Schema schema;
    const int rule=schema_for_dataset(schema);
    if(rule<0)return false;
    cx::ModelArena model;
    cx::JsonWire wire,canonical,second;
    cx::JsonParseResult parsed{};
    cx::JsonSerializeResult written{};
    cx::SchemaValidationResult checked{};
    for(int round=0;round<4;++round) {
        if(!dataset(wire,round) || cx::parse_json(wire,model,parsed)!=cx::JsonParseStatus::ok ||
           parsed.source_bytes!=wire.size() || parsed.bytes_examined!=wire.size() ||
           parsed.consumed_bytes!=wire.size() || parsed.nodes!=36 || parsed.strings!=36 ||
           parsed.keys!=27 || parsed.escape_sequences!=7 || parsed.unicode_units!=4 ||
           parsed.max_depth!=3 || parsed.text_bytes!=164 || !check_values(model,round))return false;
        if(cx::validate_schema(model,schema,rule,checked)!=cx::SchemaStatus::valid ||
           !schema_counts(checked))return false;
        if(round==0) {
            unsigned measured=checked.work_steps;
            if(cx::validate_schema(model,schema,rule,checked,16,measured)!=cx::SchemaStatus::valid ||
               !schema_counts(checked))return false;
            if(cx::validate_schema(model,schema,rule,checked,16,measured-1)!=cx::SchemaStatus::budget_exceeded ||
               checked.valid() || checked.work_steps!=measured-1)return false;
            if(cx::validate_schema(model,schema,rule,checked,2)!=cx::SchemaStatus::depth_exceeded ||
               checked.depth!=3)return false;
        }
        if(cx::serialize_json(model,canonical,written)!=cx::JsonSerializeStatus::ok ||
           written.bytes_written!=canonical.size() || written.nodes!=36 || written.strings!=36 ||
           written.keys!=27 || written.escape_sequences!=4 || written.max_depth!=3 || written.text_bytes!=164)return false;
        cx::ModelArena restored;
        if(cx::parse_json(canonical,restored,parsed)!=cx::JsonParseStatus::ok ||
           parsed.bytes_examined!=canonical.size() || parsed.nodes!=36 || parsed.text_bytes!=164 ||
           !check_values(restored,round) || cx::validate_schema(restored,schema,rule,checked)!=cx::SchemaStatus::valid ||
           !schema_counts(checked) || cx::serialize_json(restored,second,written)!=cx::JsonSerializeStatus::ok ||
           !same_wire(canonical,second))return false;
    }
    // Parser failure retains the last genuinely parsed model exactly.
    const cx::JsonParseStatus status[5]{cx::JsonParseStatus::duplicate_key,cx::JsonParseStatus::invalid_escape,
        cx::JsonParseStatus::invalid_number,cx::JsonParseStatus::trailing_input,cx::JsonParseStatus::truncated};
    const char* bad[5]{"{\"id\":1,\"\\u0069d\":2}","\"\\uD800x\"","01","{}[]","[1,"};
    for(int i=0;i<5;++i) {
        if(!wire_load(wire,bad[i]) || cx::parse_json(wire,model,parsed)!=status[i] ||
           parsed.error_offset<0 || parsed.error_offset>wire.size() || parsed.bytes_examined>wire.size() ||
           !check_values(model,3))return false;
    }
    if(!wire_load(wire,"\"") || !wire.try_append(0xc0) || !wire.try_append(0x80) || !wire.try_append(34) ||
       cx::parse_json(wire,model,parsed)!=cx::JsonParseStatus::invalid_utf8 || parsed.error_offset!=1 ||
       !check_values(model,3))return false;
    // Legal lexical form beyond actual owned capacity.
    wire.clear();
    for(int i=0;i<17;++i)if(!wire.try_append(91))return false;
    if(!wire.try_append(48))return false;
    for(int i=0;i<17;++i)if(!wire.try_append(93))return false;
    if(cx::parse_json(wire,model,parsed)!=cx::JsonParseStatus::depth_limit || !check_values(model,3))return false;
    wire.clear();if(!wire.try_append(91))return false;
    for(int i=0;i<64;++i) {
        if(i!=0&&!wire.try_append(44))return false;
        if(!wire_append(wire,"null"))return false;
    }
    if(!wire.try_append(93) || cx::parse_json(wire,model,parsed)!=cx::JsonParseStatus::capacity ||
       parsed.nodes!=64 || !check_values(model,3))return false;
    wire.clear();if(!wire.try_append(34))return false;
    for(int i=0;i<65;++i)if(!wire.try_append(65))return false;
    if(!wire.try_append(34) || cx::parse_json(wire,model,parsed)!=cx::JsonParseStatus::capacity ||
       !check_values(model,3))return false;
    wire.clear();for(int i=0;i<33;++i)if(!wire.try_append(49))return false;
    if(cx::parse_json(wire,model,parsed)!=cx::JsonParseStatus::capacity || !check_values(model,3))return false;
    cx::JsonWire tiny;
    if(!tiny.try_set_capacity(8) || !wire_load(tiny,"keep") ||
       cx::serialize_json(model,tiny,written)!=cx::JsonSerializeStatus::capacity ||
       tiny.size()!=4 || written.bytes_written!=8)return false;
    cx::JsonWire sentinel;
    if(!wire_load(sentinel,"keep") || !same_wire(tiny,sentinel))return false;
    return cx::serialize_json(model,second,written)==cx::JsonSerializeStatus::ok && same_wire(canonical,second);
}

static bool schema_refusals() {
    cx::Schema schema;
    int integer=schema.add_integer(0,100),str=schema.add_string_bytes(1,3);
    int object=schema.add_object();
    if(integer<0 || str<0 || object<0 || !add_field(schema,object,"id",integer) ||
       !add_field(schema,object,"name",str))return false;
    const char* cases[6]{"{\"id\":2147483648,\"name\":\"A\"}","{\"id\":1.25,\"name\":\"A\"}",
        "{\"id\":1,\"name\":\"abcd\"}","{\"id\":1}","{\"id\":1,\"name\":\"A\",\"extra\":null}",
        "{\"id\":true,\"name\":\"A\"}"};
    const cx::SchemaStatus statuses[6]{cx::SchemaStatus::integer_range,cx::SchemaStatus::integer_required,
        cx::SchemaStatus::string_length,cx::SchemaStatus::missing_field,cx::SchemaStatus::unknown_field,
        cx::SchemaStatus::type_mismatch};
    cx::JsonWire wire;
    cx::ModelArena doc;
    cx::JsonParseResult parsed{};
    cx::SchemaValidationResult result{};
    for(int i=0;i<6;++i) {
        if(!wire_load(wire,cases[i]) || cx::parse_json(wire,doc,parsed)!=cx::JsonParseStatus::ok ||
           cx::validate_schema(doc,schema,object,result)!=statuses[i] || result.valid())return false;
        const char* expected=i==2||i==3?"name":i==4?"extra":"id";
        if(!equal_bytes(result.key,expected,i==2||i==3?4:i==4?5:2) ||
           (i==3 && (result.node!=-1 || result.parent<0)) || (i==4 && result.rule!=-1))return false;
    }
    if(!wire_load(wire,"{\"id\":1e1,\"name\":\"A\"}") ||
       cx::parse_json(wire,doc,parsed)!=cx::JsonParseStatus::ok ||
       cx::validate_schema(doc,schema,object,result)!=cx::SchemaStatus::valid)return false;
    return true;
}
int main() {
    if(!dataset_work())return 1;
    if(!schema_refusals())return 2;
    return 42;
}

