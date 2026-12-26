// SPDX-License-Identifier: Apache-2.0
#include <cx/system/environment.hpp>
#include <cassert>
#include <cstdio>
using cx::ByteBuffer;
using cx::system::Environment;
using cx::system::EnvironmentStatus;
ByteBuffer bytes(const char* p,int n){ByteBuffer b;for(int i=0;i<n;++i)assert(b.try_append(static_cast<unsigned char>(p[i])));return b;}
bool same(const ByteBuffer& a,const char* p,int n){if(a.size()!=n)return false;for(int i=0;i<n;++i){unsigned int v=0;if(!a.try_read(i,v)||v!=static_cast<unsigned char>(p[i]))return false;}return true;}
int main(){
    Environment e;auto key=bytes("CX_TASK_A",9);auto value=bytes("x=y",3);ByteBuffer output;
    assert(e.set(key,value)==EnvironmentStatus::ok&&e.count()==1);
    assert(e.get(key,output)==EnvironmentStatus::ok&&same(output,"x=y",3));
    assert(e.set(key,bytes("",0))==EnvironmentStatus::ok&&e.count()==1);
    assert(e.get(key,output)==EnvironmentStatus::ok&&output.empty());
    char record[64];assert(e.try_entry(0,record,64)&&record[9]=='='&&record[10]==0);
    record[0]='Q';assert(!e.try_entry(0,record,10)&&record[0]=='Q'&&!e.try_entry(1,record,64));
    assert(e.set(bytes("bad-key",7),value)==EnvironmentStatus::invalid_key);
    assert(e.set(bytes("",0),value)==EnvironmentStatus::invalid_key);
    assert(e.set(bytes("1bad",4),value)==EnvironmentStatus::invalid_key);
    assert(e.set(bytes("a=b",3),value)==EnvironmentStatus::invalid_key);
    ByteBuffer nul;assert(nul.try_append(0));assert(e.set(key,nul)==EnvironmentStatus::invalid_value);
    ByteBuffer big;for(int i=0;i<63;++i)assert(big.try_append(65));
    assert(e.set(key,big)==EnvironmentStatus::too_large);
    assert(e.get(key,output)==EnvironmentStatus::ok&&output.empty());
    for(int i=0;i<7;++i){char name[2]={'K',static_cast<char>('0'+i)};assert(e.set(bytes(name,2),value)==EnvironmentStatus::ok);}
    assert(e.count()==8&&e.set(bytes("EXTRA",5),value)==EnvironmentStatus::full);
    assert(e.set(key,bytes("42",2))==EnvironmentStatus::ok&&e.count()==8);
    ByteBuffer tiny;assert(tiny.try_set_capacity(1)&&tiny.try_append(7));
    assert(e.get(key,tiny)==EnvironmentStatus::insufficient_output);
    unsigned int v=0;assert(tiny.try_read(0,v)&&v==7);
    assert(e.get(bytes("NoSuch",6),tiny)==EnvironmentStatus::not_found&&tiny.try_read(0,v)&&v==7);
    assert(e.get(key,output)==EnvironmentStatus::ok&&same(output,"42",2));
    assert(e.try_entry(0,record,64)&&record[9]=='='&&record[10]=='4'&&record[11]=='2'&&record[12]==0);
    std::puts("CORE_SYSTEM_ENVIRONMENT_UNIT_PASS entries=8 stableUpsert=1 boundedCopy=1");
}
