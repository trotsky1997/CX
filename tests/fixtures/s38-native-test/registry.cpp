// SPDX-License-Identifier: Apache-2.0
#include <cx/test/native_test.hpp>

using cx::ByteBuffer;
using namespace cx::test;

static int observed[8]={0,0,0,0,0,0,0,0};
static int order_count=0;
static bool limit_return=false;
static NativeTestRegistry* active_registry=nullptr;

static bool put(ByteBuffer& bytes,const char* text) noexcept {
    bytes.clear();
    for(int i=0;text[i];++i)
        if(!bytes.try_append(static_cast<unsigned char>(text[i])))return false;
    return true;
}
static bool same(const ByteBuffer& bytes,const char* text) noexcept {
    int i=0;
    while(text[i]) {
        unsigned int c=0;
        if(!bytes.try_read(i,c)||c!=static_cast<unsigned char>(text[i]))return false;
        ++i;
    }
    return bytes.size()==i;
}
static bool byte_at(const ByteBuffer& bytes,int i,unsigned int expected) noexcept {
    unsigned int c=256u;
    return bytes.try_read(i,c)&&c==expected;
}
static void mark(int value) noexcept {
    if(order_count<8)observed[order_count++]=value;
}
static void passing(NativeTestCase& state) noexcept {
    mark(1);
    ByteBuffer invalid;
    (void)invalid.try_append(192u);
    (void)state.expect(true);
    (void)state.expect(true,invalid); // passing diagnostics are not read
}
static void failing(NativeTestCase& state) noexcept {
    mark(2);
    ByteBuffer first,later;
    (void)first.try_append(65u);(void)first.try_append(0u);(void)first.try_append(34u);
    (void)later.try_append(192u);
    (void)state.expect(false,first);
    (void)state.expect(true);
    (void)state.expect(false,later); // first exact diagnostic is retained
}
static void limited(NativeTestCase& state) noexcept {
    mark(3);
    for(unsigned int i=0;i<64u;++i)(void)state.expect(true);
    limit_return=state.expect(true)||state.expect(false);
}
static void empty(NativeTestCase&) noexcept {mark(4);}
static void invalid_diagnostic(NativeTestCase& state) noexcept {
    mark(5);
    ByteBuffer invalid;
    (void)invalid.try_append(192u);
    (void)state.expect(false,invalid);
}
static void reentrant(NativeTestCase& state) noexcept {
    mark(6);
    NativeTestSummary untouched;untouched.registered=99u;
    ByteBuffer name;(void)put(name,"reenter");
    (void)state.expect(active_registry&&active_registry->run(untouched)==NativeTestStatus::already_running&&
                       untouched.registered==99u);
    (void)state.expect(active_registry&&active_registry->register_case(100,name,passing)==NativeTestStatus::already_running);
}
static bool register_named(NativeTestRegistry& registry,int id,const char* text,NativeTestFunction entry) noexcept {
    ByteBuffer name;
    return put(name,text)&&registry.register_case(id,name,entry)==NativeTestStatus::ok;
}
int main() {
    NativeTestRegistry registry;
    ByteBuffer name;
    if(!registry.try_set_capacity(7)||registry.capacity()!=7)return 1;
    if(!put(name,"alpha")||registry.register_case(0,name,passing)!=NativeTestStatus::invalid_id||
       registry.register_case(1,name,nullptr)!=NativeTestStatus::invalid_callback||registry.size()!=0)return 2;
    if(!put(name,"bad name")||registry.register_case(1,name,passing)!=NativeTestStatus::invalid_name||
       registry.size()!=0)return 3;
    if(!put(name,"abcdefghijklmnopqrstuvwxyz1234567")||
       registry.register_case(1,name,passing)!=NativeTestStatus::invalid_name)return 4;
    if(!put(name,"alpha")||registry.register_case(17,name,passing)!=NativeTestStatus::ok)return 5;
    if(!put(name,"alias")||registry.register_case(17,name,failing)!=NativeTestStatus::duplicate_id||
       !put(name,"alpha")||registry.register_case(18,name,failing)!=NativeTestStatus::duplicate_name||
       registry.size()!=1||registry.try_set_capacity(8))return 6;
    if(!register_named(registry,4,"mixed.fail",failing)||
       !register_named(registry,28,"limited",limited)||
       !register_named(registry,2,"empty",empty)||
       !register_named(registry,11,"invalid",invalid_diagnostic)||
       !register_named(registry,6,"beta",passing)||
       !register_named(registry,1,"reentrant",reentrant)||
       registry.size()!=7)return 7;
    if(!put(name,"last")||registry.register_case(99,name,passing)!=NativeTestStatus::capacity||registry.size()!=7)return 8;
    NativeTestResult result;result.id=100;
    if(registry.try_result(0,result)||result.id!=100)return 9;
    NativeTestSummary summary;
    active_registry=&registry;
    if(registry.run(summary)!=NativeTestStatus::ok||!registry.completed()||summary.all_passed())return 10;
    active_registry=nullptr;
    if(order_count!=7||observed[0]!=1||observed[1]!=2||observed[2]!=3||
       observed[3]!=4||observed[4]!=5||observed[5]!=1||observed[6]!=6||limit_return)return 11;
    if(summary.registered!=7u||summary.executed!=7u||summary.passed!=3u||summary.failed!=4u||
       summary.assertions!=74u||summary.failures!=3u||summary.limited_cases!=1u||
       summary.empty_cases!=1u||summary.invalid_diagnostic_cases!=1u)return 12;
    if(!registry.try_result(0,result)||result.id!=17||!same(result.name,"alpha")||
       result.state!=NativeTestState::passed||result.assertions!=2u||result.failures||
       !result.diagnostic_valid||result.first_diagnostic.size()!=0)return 13;
    if(!registry.try_result(1,result)||result.id!=4||result.state!=NativeTestState::failed||
       result.assertions!=3u||result.failures!=2u||!result.diagnostic_valid||
       result.first_diagnostic.size()!=3||!byte_at(result.first_diagnostic,0,65u)||
       !byte_at(result.first_diagnostic,1,0u)||!byte_at(result.first_diagnostic,2,34u))return 14;
    if(!registry.try_result(2,result)||result.id!=28||result.state!=NativeTestState::failed||
       result.assertions!=64u||result.failures||!result.assertion_limit||!result.diagnostic_valid)return 15;
    if(!registry.try_result(3,result)||result.id!=2||result.state!=NativeTestState::failed||
       result.assertions||result.failures||result.assertion_limit||!result.diagnostic_valid)return 16;
    if(!registry.try_result(4,result)||result.id!=11||result.state!=NativeTestState::failed||
       result.assertions!=1u||result.failures!=1u||result.diagnostic_valid||result.first_diagnostic.size()!=0)return 17;
    if(!registry.try_result(5,result)||result.id!=6||result.state!=NativeTestState::passed||
       result.assertions!=2u||result.failures||result.assertion_limit||!result.diagnostic_valid||
       result.first_diagnostic.size()!=0)return 18;
    if(!registry.try_result(6,result)||result.id!=1||result.state!=NativeTestState::passed||
       result.assertions!=2u||result.failures)return 19;
    if(registry.try_result(7,result)||result.id!=1||registry.try_result(-1,result)||result.id!=1)return 20;
    NativeTestSummary untouched;untouched.registered=88u;
    if(registry.run(untouched)!=NativeTestStatus::already_run||untouched.registered!=88u||
       registry.register_case(99,name,passing)!=NativeTestStatus::already_run||order_count!=7)return 21;

    NativeTestRegistry none;
    if(!none.try_set_capacity(0)||none.register_case(1,name,passing)!=NativeTestStatus::capacity||
       none.run(untouched)!=NativeTestStatus::ok||untouched.registered!=0u||untouched.executed!=0u||
       untouched.all_passed()||none.try_result(0,result))return 22;
    NativeTestRegistry all;
    if(!register_named(all,8,"pass",passing)||all.run(untouched)!=NativeTestStatus::ok||
       !untouched.all_passed()||untouched.executed!=1u||untouched.assertions!=2u||
       untouched.failed||order_count!=8||observed[7]!=1)return 23;
    return 42;
}
