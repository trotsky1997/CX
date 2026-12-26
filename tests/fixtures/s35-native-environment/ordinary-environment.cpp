#include <cx/system/native_environment.hpp>
using cx::ByteBuffer;
using cx::system::Environment;
using cx::system::EnvironmentStatus;
bool bytes(const char* text,int length,ByteBuffer& output) {
    output.clear();
    for(int i=0;i<length;++i)
        if(!output.try_append(static_cast<unsigned char>(text[i])))return false;
    return true;
}
bool equal(const ByteBuffer& input,const char* text,int length) {
    if(input.size()!=length)return false;
    for(int i=0;i<length;++i){
        unsigned int value=0;
        if(!input.try_read(i,value)||value!=static_cast<unsigned int>(static_cast<unsigned char>(text[i])))return false;
    }
    return true;
}
int main(int argc,char** argv,char** envp) {
    if(argc!=1||!argv||!envp)return 1;
    Environment local;ByteBuffer key,value,out;
    if(!bytes("CX_TASK_VALUE",13,key)||!bytes("17",2,value)||
       local.set(key,value)!=EnvironmentStatus::ok||local.count()!=1)return 2;
    if(!bytes("42",2,value)||local.set(key,value)!=EnvironmentStatus::ok||local.count()!=1||
       local.get(key,out)!=EnvironmentStatus::ok||!equal(out,"42",2))return 3;
    ByteBuffer empty;
    if(!bytes("CX_TASK_EMPTY",13,key)||local.set(key,empty)!=EnvironmentStatus::ok||local.count()!=2)return 4;
    char entry[64];
    if(!local.try_entry(0,entry,64)||entry[0]!='C'||entry[13]!='='||entry[14]!='4'||entry[15]!='2'||entry[16]!=0)return 5;
    entry[0]='X';if(local.try_entry(1,entry,1)||entry[0]!='X'||local.try_entry(2,entry,64))return 6;
    if(!bytes("1INVALID",8,key)||local.set(key,value)!=EnvironmentStatus::invalid_key||local.count()!=2)return 7;
    if(!bytes("CX_TASK_VALUE",13,key)||!value.try_append(0u)||
       local.set(key,value)!=EnvironmentStatus::invalid_value||
       local.get(key,out)!=EnvironmentStatus::ok||!equal(out,"42",2))return 8;
    if(cx::system::read_child_environment(envp,key,out)!=EnvironmentStatus::ok||!equal(out,"42",2))return 9;
    if(!bytes("CX_TASK_EMPTY",13,key)||cx::system::read_child_environment(envp,key,out)!=EnvironmentStatus::ok||!out.empty())return 10;
    if(!bytes("NX",2,out)||!bytes("CX_TASK_ABSENT",14,key)||
       cx::system::read_child_environment(envp,key,out)!=EnvironmentStatus::not_found||!equal(out,"NX",2))return 11;
    ByteBuffer tiny;if(!tiny.try_set_capacity(1)||!tiny.try_append(7u)||!bytes("CX_TASK_VALUE",13,key))return 12;
    unsigned int preserved=0;
    if(cx::system::read_child_environment(envp,key,tiny)!=EnvironmentStatus::insufficient_output||
       tiny.size()!=1||!tiny.try_read(0,preserved)||preserved!=7u)return 13;
    const char* duplicate[3]{"CX_TASK_VALUE=42","CX_TASK_VALUE=17",nullptr};
    if(cx::system::read_child_environment(duplicate,key,out)!=EnvironmentStatus::invalid_environment||
       !equal(out,"NX",2))return 14;
    const char* too_many[10]{"CX_TASK_VALUE=42","CX_TASK_A0=x","CX_TASK_A1=x","CX_TASK_A2=x",
       "CX_TASK_A3=x","CX_TASK_A4=x","CX_TASK_A5=x","CX_TASK_A6=x","CX_TASK_A7=x",nullptr};
    if(cx::system::read_child_environment(too_many,key,out)!=EnvironmentStatus::invalid_environment||
       !equal(out,"NX",2))return 15;
    if(cx::system::read_child_environment(nullptr,key,out)!=EnvironmentStatus::invalid_environment||
       !equal(out,"NX",2))return 16;
    return 42;
}
