// SPDX-License-Identifier: Apache-2.0
#include <utility>
#include <type_traits>
#include <string>
#include <map>
#include <tuple>
using Scalars=std::pair<int,long>;
using Owned=std::pair<const std::string,std::string>;
using KeyValue=std::pair<const std::string,int>;
using Refs=std::pair<int&,int&>;
struct ExplicitDefault { int value; explicit ExplicitDefault() noexcept : value(7){} };
struct NoDefault { int value; explicit NoDefault(int n) noexcept :value(n){} };
static_assert(!__is_aggregate(Scalars));
static_assert(std::is_same<Scalars,cx::rt::pair<int,long>>::value);
static_assert(std::is_default_constructible<Scalars>::value);
static_assert(std::is_constructible<Scalars,int,long>::value);
static_assert(!std::is_constructible<Scalars,int>::value);
static_assert(std::is_constructible<Scalars,const Scalars&>::value);
static_assert(std::is_constructible<Scalars,Scalars&&>::value);
static_assert(std::is_move_assignable<Scalars>::value);
static_assert(std::is_copy_assignable<Scalars>::value);
static_assert(std::is_default_constructible<Owned>::value);
static_assert(!std::is_constructible<Owned,std::string>::value);
static_assert(!std::is_constructible<KeyValue,std::string>::value);
static_assert(std::is_constructible<Owned,std::string,std::string>::value);
static_assert(std::is_constructible<Owned,const Owned&>::value);
static_assert(std::is_constructible<Owned,Owned&&>::value);
static_assert(!std::is_copy_assignable<Owned>::value);
static_assert(!std::is_move_assignable<Owned>::value);
static_assert(std::is_default_constructible<std::pair<ExplicitDefault,int>>::value);
static_assert(!std::is_default_constructible<std::pair<NoDefault,int>>::value);
static_assert(std::is_constructible<std::pair<NoDefault,int>,int,int>::value);
static_assert(std::is_constructible<Refs,int&,int&>::value);
static_assert(!std::is_constructible<Refs,int,int>::value);
static_assert(!std::is_constructible<std::pair<const int&,int>,double,int>::value);
static_assert(std::is_same<std::map<int,int>::value_type,std::pair<const int,int>>::value);
static_assert(std::tuple_size<Scalars>::value==2);
static_assert(std::is_same<std::tuple_element<1,Scalars>::type,long>::value);
Scalars brace_return(){return {42,7l};}
Scalars empty_return(){return {};}
int main(){
    Scalars d=empty_return(),p=brace_return();
    if(d.first!=0||d.second!=0||p.first!=42||p.second!=7)return 1;
    Scalars assigned;assigned=p;Scalars moved=std::move(assigned);assigned=std::move(moved);
    if(assigned.first!=42||assigned.second!=7||std::get<0>(assigned)!=42||std::get<1>(assigned)!=7)return 2;
    std::pair<ExplicitDefault,int> def;if(def.first.value!=7||def.second!=0)return 3;
    std::pair<NoDefault,int> explicit_value(42,7);
    if(explicit_value.first.value!=42||explicit_value.second!=7)return 4;
    int x=3,y=4;Refs refs(x,y);refs.first=42;refs.second=7;
    if(x!=42||y!=7)return 5;
    std::string key("immutable key"),value("owned mapped value");
    const auto* original_key=key.data();const auto* original_value=value.data();
    Owned owned(std::move(key),std::move(value));
    if(!key.empty()||!value.empty()||owned.first.data()!=original_key||owned.second.data()!=original_value)return 6;
    Owned copy(owned);
    if(copy.first.data()==owned.first.data()||copy.second.data()==owned.second.data()||
       copy.first!=owned.first||copy.second!=owned.second)return 7;
    copy.second[0]='X';if(owned.second[0]!='o')return 8;
    Owned transferred(std::move(owned));
    if(transferred.first.data()==original_key||owned.first.data()!=original_key||
       transferred.first!="immutable key"||transferred.second.data()!=original_value||
       !owned.second.empty())return 9;
    std::map<int,int> map;
    auto inserted=map.emplace(2,42);
    auto other=map.insert({1,7});
    if(!inserted.second||!other.second||inserted.first->first!=2||inserted.first->second!=42||
       map.begin()->first!=1||map.begin()->second!=7||map.size()!=2)return 10;
    int a=0;long b=0;std::tie(a,b)=p;
    if(a!=42||b!=7)return 11;
    return 42;
}
