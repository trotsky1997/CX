// SPDX-License-Identifier: Apache-2.0
#include <cx/json_profile.hpp>
// On the actual GNU maintenance target the optional header was not opened.
// The independent std::any control below deliberately owns its own include.
#if defined(_GLIBCXX_ANY) || defined(_LIBCPP_ANY)
#error "the CX JSON profile unexpectedly brought in std::any"
#endif
#include <any>
#include <iostream>
#include <string>
#include <typeinfo>
#include <vector>

using Json=nlohmann::json;
template<class J>
concept HasAnyGet=requires(const J& value){ value.template get<std::any>(); };
template<class J>
concept HasAnyOperator=requires(const J& value){ value.operator std::any(); };
static_assert(!HasAnyGet<Json>);
static_assert(!HasAnyOperator<Json>);
static_assert(!std::is_constructible_v<Json, std::any>);

struct Base { virtual ~Base()=default; };
struct Derived final : Base { int value=42; };

int main(){
    const auto value=Json::parse(R"({"n":42,"ok":true,"name":"cx","items":[1,2,3]})");
    if(value.at("n").get<int>()!=42 || !value.at("ok").get<bool>() ||
       value.at("name").get<std::string>()!="cx" ||
       value.at("items").get<std::vector<int>>()!=std::vector<int>{1,2,3})return 1;
    // The existing ordinary JSON implicit-conversion surface remains real.
    const int n=value.at("n");
    const bool ok=value.at("ok");
    const std::string name=value.at("name");
    const std::vector<int> items=value.at("items");
    if(n!=42||!ok||name!="cx"||items!=std::vector<int>{1,2,3})return 2;
    const std::string wire=value.dump();
    if(Json::parse(wire)!=value)return 3;
    // std::any is an independent owning host capability, not a JSON get.
    std::any box=value;
    if(box.type()!=typeid(Json)||std::any_cast<const Json&>(box)!=value)return 4;
    box=42;
    if(std::any_cast<int>(&box)==nullptr||std::any_cast<int>(box)!=42||
       std::any_cast<Json>(&box)!=nullptr)return 5;
    Derived actual; Base& object=actual;
    const auto* selected=dynamic_cast<const Derived*>(&object);
    if(typeid(object)!=typeid(Derived)||!selected||selected->value!=42)return 6;
    std::cout<<"JSON_ANY_PROFILE_PASS get=4 implicit=4 roundtrip=1 any_owner=2 rtti=2 negative_traits=3 wire="<<wire.size()<<"\n";
    return 42;
}
