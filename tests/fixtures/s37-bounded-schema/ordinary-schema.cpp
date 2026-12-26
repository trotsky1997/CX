#include <cx/model/bounded_json.hpp>
#include <cx/model/bounded_schema.hpp>
using namespace cx;
ByteBuffer key(const char* text){
    ByteBuffer out;for(int i=0;text[i]!=0;++i)(void)out.try_append(static_cast<unsigned char>(text[i]));return out;
}
bool same(const ByteBuffer& value,const char* text){
    int i=0;while(text[i]!=0){unsigned int b=0;if(!value.try_read(i,b)||b!=static_cast<unsigned char>(text[i]))return false;++i;}
    return i==value.size();
}
bool load(const char* text,ModelArena& model){
    JsonWire wire;for(int i=0;text[i]!=0;++i)if(!wire.try_append(static_cast<unsigned char>(text[i])))return false;
    JsonParseResult parsed;return parse_json(wire,model,parsed)==JsonParseStatus::ok;
}
bool rejected(ModelArena& model,const Schema& schema,int root,const char* text,SchemaStatus expected,const char* field){
    if(!load(text,model))return false;
    SchemaValidationResult result;
    auto status=validate_schema(model,schema,root,result);
    if(status!=expected||result.status!=expected||result.valid()||!same(result.key,field))return false;
    if(expected==SchemaStatus::missing_field)return result.node==-1&&result.parent>=0&&result.ordinal==-1;
    if(expected==SchemaStatus::unknown_field)return result.node>=0&&result.parent>=0&&result.rule==-1&&result.ordinal>=0;
    if(expected==SchemaStatus::type_mismatch)return result.has_actual&&result.has_expected&&
        result.actual==ModelKind::string&&result.expected==ModelKind::number&&result.node>=0;
    return result.node>=0&&result.rule>=0&&result.parent>=0;
}
int main(){
    Schema schema;
    int text=schema.add_string_bytes(1,4),count=schema.add_integer(0,100),flag=schema.add_bool();
    int id=schema.add_integer(1,9),ratio=schema.add_number(),item=schema.add_object();
    if(text<0||count<0||flag<0||id<0||ratio<0||item<0||
       !schema.add_field(item,key("id"),id,true)||!schema.add_field(item,key("label"),text,true))return 1;
    int items=schema.add_array(item,2,2),root=schema.add_object();
    if(items<0||root<0||!schema.add_field(root,key("name"),text,true)||!schema.add_field(root,key("count"),count,true)||
       !schema.add_field(root,key("enabled"),flag,true)||!schema.add_field(root,key("items"),items,true)||
       !schema.add_field(root,key("ratio"),ratio,false))return 2;
    const int previous=schema.field_count();
    if(schema.add_field(root,key("count"),count,false)||schema.add_field(root,key("loop"),root,true)||
       schema.field_count()!=previous||schema.add_integer(2,1)>=0||schema.add_string_bytes(0,65)>=0)return 3;
    ModelArena model;
    const char* good="{\"name\":\"job\",\"count\":4.2e1,\"enabled\":true,\"items\":[{\"id\":1,\"label\":\"x\"},{\"id\":2,\"label\":\"\\u00e9\"}],\"ratio\":0.125}";
    if(!load(good,model))return 4;
    SchemaValidationResult result;
    if(validate_schema(model,schema,root,result)!=SchemaStatus::valid||!result.valid()||
       result.node_checks!=12u||result.integer_checks!=3u||result.string_checks!=3u||result.container_checks!=4u||
       result.child_probes!=11u||result.child_edges!=11u||result.key_reads!=9u||result.field_checks!=21u||
       result.key_byte_checks!=43u||result.required_checks!=9u||result.work_steps!=126u||result.max_depth_reached!=3u)return 5;
    const unsigned int baseline=result.work_steps;
    if(validate_schema(model,schema,root,result,2)!=SchemaStatus::depth_exceeded||
       result.depth!=3||!same(result.key,"id")||result.node<0)return 6;
    if(validate_schema(model,schema,root,result,16,baseline-1u)!=SchemaStatus::budget_exceeded||
       result.work_steps!=baseline-1u||result.valid())return 7;
    if(!rejected(model,schema,root,"{\"name\":\"job\",\"count\":42,\"items\":[]}",SchemaStatus::missing_field,"enabled"))return 8;
    if(!rejected(model,schema,root,"{\"name\":\"job\",\"count\":42,\"enabled\":true,\"items\":[],\"extra\":null}",SchemaStatus::unknown_field,"extra"))return 9;
    if(!rejected(model,schema,root,"{\"name\":\"job\",\"count\":\"42\",\"enabled\":true,\"items\":[]}",SchemaStatus::type_mismatch,"count"))return 10;
    if(!rejected(model,schema,root,"{\"name\":\"job\",\"count\":2147483648,\"enabled\":true,\"items\":[]}",SchemaStatus::integer_range,"count"))return 11;
    if(!rejected(model,schema,root,"{\"name\":\"job\",\"count\":4.25,\"enabled\":true,\"items\":[]}",SchemaStatus::integer_required,"count"))return 12;
    if(!rejected(model,schema,root,"{\"name\":\"longer\",\"count\":42,\"enabled\":true,\"items\":[]}",SchemaStatus::string_length,"name"))return 13;
    if(!rejected(model,schema,root,"{\"name\":\"job\",\"count\":42,\"enabled\":true,\"items\":[]}",SchemaStatus::array_length,"items"))return 14;
    if(!load(good,model)||validate_schema(model,schema,root,result)!=SchemaStatus::valid||result.work_steps!=baseline)return 15;
    return 42;
}
