// SPDX-License-Identifier: Apache-2.0
#include "migration_consumer_machine.hpp"
#include <new>
using cx::Machine;
using cx::migration::ConsumerMachine;

static bool matches(const Machine* value,const Machine& expected){
    return value&&value->id==expected.id&&value->os==expected.os&&
           value->arch==expected.arch&&value->abi==expected.abi;
}
static bool independent(const Machine* value,const Machine& source){
    return value&&value->id.data()!=source.id.data()&&value->os.data()!=source.os.data()&&
           value->arch.data()!=source.arch.data()&&value->abi.data()!=source.abi.data();
}
static int failure(){
    // Real process-local 16MiB address-space cap; initial source capacity
    // 8MiB fits, its second owning copy does not.
    Machine source;
    source.id="large";
    constexpr std::size_t extent=4ul*1024*1024+1;
    source.os=std::string(extent,'x');
    source.os[0]='a';source.os[extent-1]=static_cast<char>(0x80);
    source.arch="aarch64";source.abi="gnu";
    if(source.os.capacity()!=8ul*1024*1024)return 20;
    ConsumerMachine owner;
    bool refused=false;
    try{owner.select(source);}catch(const std::bad_alloc&){refused=true;}
    if(!refused||owner.selected())return 21;
    Machine retained;
    retained.id="linux-x64";retained.os="linux";retained.arch="x86_64";retained.abi="gnu";
    owner.select(retained);
    const auto* old=owner.selected();
    if(!matches(old,retained)||!independent(old,retained))return 22;
    const auto* old_id=old->id.data();
    const auto* old_os=old->os.data();
    const auto* old_arch=old->arch.data();
    const auto* old_abi=old->abi.data();
    refused=false;
    try{owner.select(source);}catch(const std::bad_alloc&){refused=true;}
    if(!refused||owner.selected()!=old||!matches(old,retained)||
       old->id.data()!=old_id||old->os.data()!=old_os||old->arch.data()!=old_arch||old->abi.data()!=old_abi)return 23;
    if(source.os.size()!=extent||source.os[0]!='a'||source.os[extent-1]!=static_cast<char>(0x80))return 24;
    return 42;
}
int main(int argc,char**){
    if(argc==2)return failure();
    ConsumerMachine owner;
    if(owner.selected())return 1;
    Machine source;
    source.id="linux-x64";source.os="linux";source.arch="x86_64";source.abi="gnu";
    owner.select(source);
    const auto* selected=owner.selected();
    if(!matches(selected,source)||!independent(selected,source))return 2;
    source.id[0]='X';source.os[0]='L';source.arch[0]='A';source.abi[0]='G';
    if(selected->id!="linux-x64"||selected->os!="linux"||selected->arch!="x86_64"||selected->abi!="gnu")return 3;
    ConsumerMachine separate;
    if(separate.selected())return 4;
    separate.select(source);
    if(!matches(separate.selected(),source)||!independent(separate.selected(),source))return 5;
    const char raw[]={'x','\0',static_cast<char>(0x80),static_cast<char>(0xff),'!'};
    Machine next;
    next.id=std::string(raw,4);next.os="windows";next.arch="arm64";next.abi="msvc";
    owner.select(next);
    if(!matches(owner.selected(),next)||!independent(owner.selected(),next)||owner.selected()->id.size()!=4||
       owner.selected()->id.c_str()[4])return 6;
    for(unsigned i=0;i<4;++i)if(owner.selected()->id.data()[i]!=raw[i])return 7;
    next.id[0]='q';next.os[0]='Q';next.arch[0]='Q';next.abi[0]='Q';
    if(owner.selected()->id[0]!='x'||owner.selected()->id[1]!='\0'||
       owner.selected()->os!="windows"||owner.selected()->arch!="arm64"||owner.selected()->abi!="msvc"||
       separate.selected()->id!="Xinux-x64")return 8;
    Machine empty;
    owner.select(empty);
    if(!matches(owner.selected(),empty)||!owner.selected())return 9;
    return 42;
}
