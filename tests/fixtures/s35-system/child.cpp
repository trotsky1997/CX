#include <cx/system/native_environment.hpp>
#include <cxc/system.h>

static bool literal(cx::ByteBuffer& b,const char* s) {
    b.clear();
    for(int i=0;s[i];++i)
        if(!b.try_append(static_cast<unsigned>(static_cast<unsigned char>(s[i]))))return false;
    return true;
}
static bool equal(const cx::ByteBuffer& b,const char* s,int n) {
    if(b.size()!=n)return false;
    for(int i=0;i<n;++i) {
        unsigned value=0;
        if(!b.try_read(i,value)||value!=static_cast<unsigned>(static_cast<unsigned char>(s[i])))return false;
    }
    return true;
}
int main(int argc,char** argv,char** envp) {
    if(argc!=2 || !argv || !argv[1] || argv[1][1]!=0)return 3;
    cx::ByteBuffer key,value;
    if(!literal(key,"TRACE_TOKEN") ||
       cx::system::read_child_environment(envp,key,value)!=cx::system::EnvironmentStatus::ok ||
       !equal(value,"fixture=42",10))return 4;
    if(!literal(key,"CX_TRACE_AMBIENT_ONLY") ||
       cx::system::read_child_environment(envp,key,value)!=cx::system::EnvironmentStatus::not_found ||
       !equal(value,"fixture=42",10))return 5;
    if(!literal(key,"TRACE_MODE") ||
       cx::system::read_child_environment(envp,key,value)!=cx::system::EnvironmentStatus::ok)return 6;
    if(argv[1][0]=='n' && equal(value,"normal",6)) {
        unsigned char first[3]{78,52,50};
        unsigned char second[2]{33,10};
        if(cx_sys_fs_write(1,first,3)!=3 || cx_sys_fs_write(2,second,2)!=2)return 9;
        return 42;
    }
    if(argv[1][0]=='e' && equal(value,"error",5)) {
        unsigned char first[3]{69,48,55};
        unsigned char second[1]{10};
        if(cx_sys_fs_write(1,first,3)!=3 || cx_sys_fs_write(2,second,1)!=1)return 9;
        return 7;
    }
    return 8;
}
