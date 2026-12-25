// SPDX-License-Identifier: Apache-2.0
#include <cx/core/result.hpp>
#include <type_traits>
#include <utility>
#include <stdexcept>

struct Fixed {
    int value;
    Fixed()=delete;
    explicit constexpr Fixed(int n) noexcept:value(n){}
};
constexpr bool exact_values() {
    cx::Result<int,int> value(42);
    cx::Result<int,int> error(cx::Unexpected(42));
    const cx::Result<Fixed,int> fixed(Fixed(7));
    const cx::Result<void,int> success;
    const cx::Result<void,int> fail(cx::Unexpected(9));
    return value&&*value==42&&!error&&error.error()==42&&fixed&&fixed->value==7&&success&&!fail&&fail.error()==9;
}
static_assert(exact_values());
static_assert(!std::is_default_constructible_v<cx::Result<Fixed,int>>);
static_assert(std::is_same_v<decltype(std::declval<cx::Result<int,int>&>().value()),int&>);
static_assert(std::is_same_v<decltype(std::declval<const cx::Result<int,int>&>().value()),const int&>);
static_assert(std::is_same_v<decltype(std::declval<cx::Result<int,int>&&>().value()),int&&>);
static_assert(std::is_same_v<decltype(std::declval<cx::Result<int,int>&>().error()),int&>);
static_assert(std::is_same_v<decltype(std::declval<const cx::Result<int,int>&>().error()),const int&>);

struct SwitchValue {
    int id;
    bool bomb;
    int& live;
    SwitchValue(int n,bool throws,int& l) noexcept:id(n),bomb(throws),live(l){++live;}
    SwitchValue(const SwitchValue& other):id(other.id),bomb(other.bomb),live(other.live){
        if(bomb)throw 41;++live;
    }
    SwitchValue(SwitchValue&& other):id(other.id),bomb(other.bomb),live(other.live){
        if(bomb)throw 42;++live;
    }
    SwitchValue& operator=(const SwitchValue& other){
        if(other.bomb)throw 43;id=other.id;bomb=other.bomb;return *this;
    }
    SwitchValue& operator=(SwitchValue&& other){
        if(other.bomb)throw 44;id=other.id;bomb=other.bomb;return *this;
    }
    ~SwitchValue() noexcept {--live;}
};
#define CHECK(condition) do { if(!(condition)) return __LINE__; } while(false)

int main(){
    CHECK(exact_values());
    cx::Result<int,int> a(11),b(cx::Unexpected(12));
    auto copy=a;CHECK(copy&&copy.value()==11);
    copy=b;CHECK(!copy&&copy.error()==12);
    copy=a;CHECK(copy&&*copy==11);
    cx::Result<void,int> void_value;
    cx::Result<void,int> void_error(cx::Unexpected(13));
    void_value=void_error;CHECK(!void_value&&void_value.error()==13);
    void_value=cx::Result<void,int>();CHECK(void_value);

    bool caught=false;
    try{(void)b.value();}catch(const cx::BadResultAccess&){caught=true;}
    CHECK(caught);
    caught=false;
    try{(void)a.error();}catch(const cx::BadResultAccess&){caught=true;}
    CHECK(caught);
    cx::Result<void,int> wrong_void(cx::Unexpected(3));
    caught=false;
    try{wrong_void.value();}catch(const cx::BadResultAccess&){caught=true;}
    CHECK(caught);
    caught=false;
    try{void_value.error();}catch(const cx::BadResultAccess&){caught=true;}
    CHECK(caught);

    int live=0;
    {
        cx::Result<SwitchValue,int> source(SwitchValue(21,false,live));
        CHECK(source&&live==1);
        source->bomb=true;
        cx::Result<SwitchValue,int> destination(cx::Unexpected(99));
        caught=false;
        try{destination=source;}catch(int code){caught=code==41;}
        CHECK(caught&&!destination&&destination.error()==99&&source&&source->id==21&&live==1);
        caught=false;
        try{destination=std::move(source);}catch(int code){caught=code==42;}
        CHECK(caught&&!destination&&destination.error()==99&&live==1);
        source->bomb=false;
        destination=source;
        CHECK(destination&&destination->id==21&&live==2);
        destination=cx::Result<SwitchValue,int>(cx::Unexpected(100));
        CHECK(!destination&&destination.error()==100&&live==1);
    }
    CHECK(live==0);
    return 0;
}
