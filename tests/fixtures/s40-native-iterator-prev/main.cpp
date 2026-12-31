// SPDX-License-Identifier: Apache-2.0
#include <iterator>
#include <vector>
#include <map>
#include <type_traits>
#include <cstddef>
#include <utility>

struct Work {int inc,dec,sub;};
template<class Category> struct Cursor {
    using iterator_category=Category;
    using difference_type=std::ptrdiff_t;
    using pointer=int*;using value_type=int;using reference=int&;
    int* p;Work* work;
    Cursor& operator++(){++work->inc;++p;return *this;}
    Cursor& operator--(){++work->dec;--p;return *this;}
    Cursor& operator-=(difference_type n){++work->sub;p-=n;return *this;}
    int& operator*()const{return *p;}
};
// Exact post-append returned position shape over a real selected
// vector of const-key values. Uses the selected actual push_back
// API rather than claiming the full vendor's emplace_back.
struct Entries {
    using Entry=std::pair<const int,int>;
    using Container=std::vector<Entry>;
    Container entries;
    std::pair<Container::iterator,bool> place(int key,int value) {
        for(auto it=entries.begin();it!=entries.end();++it)
            if(it->first==key)return {it,false};
        entries.push_back(Entry{key,value});
        return {std::prev(entries.end()),true};
    }
};
int main(){
    int data[32]={};
    for(int i=0;i<32;++i)data[i]=i+10;
    Work bw{0,0,0};
    Cursor<std::bidirectional_iterator_tag> b{data+15,&bw};
    auto b1=std::prev(b);
    auto b2=std::prev(b,7);
    auto b3=std::prev(b,-5);
    auto bz=std::prev(b,0);
    if(*b!=25||*b1!=24||*b2!=18||*b3!=30||*bz!=25||bw.inc!=5||bw.dec!=8||bw.sub)return 1;
    Work rw{0,0,0};
    Cursor<std::random_access_iterator_tag> r{data+12,&rw};
    auto r1=std::prev(r,8);
    auto r2=std::prev(r,-11);
    auto rz=std::prev(r,0);
    if(*r!=22||*r1!=14||*r2!=33||*rz!=22||rw.inc||rw.dec||rw.sub!=2)return 2;

    const char bytes[]="123456";
    const char* p=bytes+4;
    static_assert(std::is_same<decltype(std::prev(p)),const char*>::value);
    if(*std::prev(p)!='4'||*std::prev(p,3)!='2'||*std::prev(p,-1)!='6'||std::prev(p,0)!=p||*p!='5')return 3;
    const char* absent=nullptr;
    if(std::prev(absent,0)!=nullptr||absent!=nullptr)return 4;
    std::vector<unsigned> vector{2u,4u,6u,8u};
    auto end=vector.end();
    if(*std::prev(end)!=8u||*std::prev(end,4)!=2u||end!=vector.end())return 5;
    auto first=vector.begin();
    if(*std::prev(first,-2)!=6u||first!=vector.begin())return 6;
    *std::prev(end)=9u;
    if(vector[3]!=9u||vector[2]!=6u)return 7;

    std::map<int,int> ordered;
    ordered.emplace(1,10);ordered.emplace(5,50);ordered.emplace(9,90);
    auto last=ordered.end();
    auto before=std::prev(last);
    if(before->first!=9||last!=ordered.end()||std::prev(last,3)->first!=1)return 8;
    auto begin=ordered.begin();
    if(std::prev(begin,-2)->first!=9||begin!=ordered.begin())return 9;
    const std::map<int,int>& constMap=ordered;
    auto stop=constMap.end();
    if(std::prev(stop)->second!=90||stop!=constMap.end())return 10;

    Entries entries;
    for(int i=0;i<12;++i){
        auto result=entries.place(i,i*4);
        if(!result.second||result.first!=std::prev(entries.entries.end())||result.first->first!=i||result.first->second!=i*4)return 11;
    }
    auto existing=entries.place(4,999);
    if(existing.second||existing.first->second!=16||entries.entries.size()!=12)return 12;
    if(std::prev(entries.entries.end())->first!=11||std::prev(entries.entries.end(),12)->first!=0)return 13;
    return 42;
}
