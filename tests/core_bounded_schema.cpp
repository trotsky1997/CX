// SPDX-License-Identifier: Apache-2.0
#include <cx/model/bounded_schema.hpp>
using namespace cx;
ByteBuffer bytes(const char* text){
    ByteBuffer out;for(int i=0;text[i]!=0;++i)(void)out.try_append(static_cast<unsigned char>(text[i]));return out;
}
bool key_is(const ByteBuffer& key,const char* text){
    int i=0;while(text[i]!=0){unsigned int b=0;if(!key.try_read(i,b)||b!=static_cast<unsigned char>(text[i]))return false;++i;}
    return i==key.size();
}
int main(){
    Schema schema;
    int integer=schema.add_integer(-2147483647-1,2147483647);
    int text=schema.add_string_bytes(2,2),null=schema.add_null();
    int items=schema.add_array(integer,2,2),root=schema.add_object();
    if(integer<0||text<0||null<0||items<0||root<0||
       !schema.add_field(root,bytes("min"),integer,true)||!schema.add_field(root,bytes("utf8"),text,true)||
       !schema.add_field(root,bytes("items"),items,true)||!schema.add_field(root,bytes("optional"),null,false))return 1;
    ModelArena model;ModelHandle object,min,utf8,array,one,two;ByteBuffer empty;
    if(model.add_root(ModelKind::object,false,empty,object)!=ModelStatus::ok||
       model.append(object,true,bytes("min"),ModelKind::number,false,bytes("-2.147483648e9"),min)!=ModelStatus::ok)return 2;
    ByteBuffer unicode;if(!unicode.try_append(0xc3)||!unicode.try_append(0xa9))return 3;
    if(model.append(object,true,bytes("utf8"),ModelKind::string,false,unicode,utf8)!=ModelStatus::ok||
       model.append(object,true,bytes("items"),ModelKind::array,false,empty,array)!=ModelStatus::ok||
       model.append(array,false,empty,ModelKind::number,false,bytes("0e9999"),one)!=ModelStatus::ok||
       model.append(array,false,empty,ModelKind::number,false,bytes("1.00e0"),two)!=ModelStatus::ok)return 4;
    SchemaValidationResult result;
    if(validate_schema(model,schema,root,result)!=SchemaStatus::valid||result.node_checks!=6u||
       result.integer_checks!=3u||result.string_checks!=1u||result.container_checks!=2u||
       result.child_edges!=5u||result.key_reads!=3u||result.max_depth_reached!=2u)return 5;
    if(validate_schema(model,schema,root,result,1)!=SchemaStatus::depth_exceeded||result.node!=one.index()||
       result.parent!=array.index()||result.ordinal!=0||result.depth!=2||!result.key.empty())return 6;
    ModelArena fractional;ModelHandle f;
    if(fractional.add_root(ModelKind::number,false,bytes("1e-9999"),f)!=ModelStatus::ok||
       validate_schema(fractional,schema,integer,result)!=SchemaStatus::integer_required||
       result.node!=f.index()||!result.has_actual||result.actual!=ModelKind::number)return 7;
    ModelArena outside;ModelHandle o;
    if(outside.add_root(ModelKind::number,false,bytes("1e9999"),o)!=ModelStatus::ok||
       validate_schema(outside,schema,integer,result)!=SchemaStatus::integer_range||result.node!=o.index())return 8;
    ModelArena missing;ModelHandle parent;
    if(missing.add_root(ModelKind::object,false,empty,parent)!=ModelStatus::ok||
       validate_schema(missing,schema,root,result)!=SchemaStatus::missing_field||
       result.node!=-1||result.parent!=parent.index()||!key_is(result.key,"min"))return 9;
    if(validate_schema(model,schema,root,result,16,0)!=SchemaStatus::budget_exceeded||result.work_steps!=0u||
       validate_schema(model,schema,-1,result)!=SchemaStatus::invalid_schema)return 10;
    return 42;
}
