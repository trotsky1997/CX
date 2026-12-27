// SPDX-License-Identifier: Apache-2.0
#include "adapter.hpp"
#include <string>
#include <vector>
#include <map>
#include <initializer_list>
#include <type_traits>

using String=std::string;
static_assert(std::is_same<decltype(std::begin(std::declval<String&>())),char*>::value);
static_assert(std::is_same<decltype(std::end(std::declval<const String&>())),const char*>::value);
static_assert(std::is_same<decltype(std::begin(std::declval<String>())),const char*>::value);
static_assert(std::is_same<decltype(std::end(std::declval<String>())),const char*>::value);
using StringAdapter=decltype(selected_probe::container_adapter(std::declval<String>()));
static_assert(std::is_same<StringAdapter,selected_probe::Adapter<const char*>>::value);

int main() {
    char raw[]={'a','b','c'};
    const int numbers[]={1,2,3,4};
    static_assert(std::is_same<decltype(std::begin(raw)),char*>::value);
    static_assert(std::is_same<decltype(std::end(numbers)),const int*>::value);
    if(std::end(raw)-std::begin(raw)!=3||std::end(numbers)-std::begin(numbers)!=4)return 1;
    *std::begin(raw)='x';
    if(raw[0]!='x'||*(std::end(numbers)-1)!=4)return 2;

    String text("adapter");
    const String& constText=text;
    if(std::begin(text)!=text.data()||std::end(text)!=text.data()+7)return 3;
    *std::begin(text)='A';
    if(*std::begin(constText)!='A'||*(std::end(constText)-1)!='r')return 4;
    StringAdapter input=selected_probe::container_adapter(constText);
    if(input.empty()||input.last-input.first!=7||*input.first!='A')return 5;
    int sum=0;
    while(!input.empty()){sum+=*input.first;std::advance(input.first,1);}
    if(sum!=705||input.first!=input.last)return 6;
    const String blank;
    auto empty=selected_probe::container_adapter(blank);
    if(!empty.empty())return 7;

    std::vector<unsigned> vector{12u,24u,36u};
    *std::begin(vector)=6u;
    const std::vector<unsigned>& constVector=vector;
    if(*std::begin(constVector)!=6u||std::end(constVector)-std::begin(constVector)!=3)return 8;
    std::map<int,int> fields;
    fields.emplace(8,80);fields.emplace(2,20);fields.emplace(5,50);
    auto m=std::begin(fields);
    m->second=21;
    const std::map<int,int>& constMap=fields;
    auto c=std::begin(constMap);
    if(c->first!=2||c->second!=21)return 9;
    auto last=std::end(constMap);
    std::advance(last,-1);
    if(last->first!=8)return 10;
    std::vector<bool> bits(9,false);
    *std::begin(bits)=true;
    const std::vector<bool>& constBits=bits;
    if(!*std::begin(constBits)||bits[1])return 11;
    auto i=std::begin(constBits);std::advance(i,9);
    if(i!=std::end(constBits))return 12;

    std::initializer_list<int> list={4,7,9};
    const std::initializer_list<int>& constList=list;
    if(*std::begin(list)!=4||std::end(list)-std::begin(list)!=3)return 13;
    if(*std::begin(constList)!=4||*(std::end(constList)-1)!=9)return 14;
    return 42;
}
