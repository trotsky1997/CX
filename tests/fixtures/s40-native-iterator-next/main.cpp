// SPDX-License-Identifier: Apache-2.0
#include <iterator>
#include <vector>
#include <map>
#include <string>
#include <cstddef>
#include <type_traits>

struct Work{int inc,dec,add;};
template<class Category> struct Cursor {
    using difference_type=std::ptrdiff_t;
    using value_type=int;
    using pointer=int*;
    using reference=int&;
    using iterator_category=Category;
    int* p;
    Work* work;
    int& operator*() const{return *p;}
    Cursor& operator++(){++work->inc;++p;return *this;}
    Cursor& operator--(){++work->dec;--p;return *this;}
    Cursor& operator+=(difference_type n){++work->add;p+=n;return *this;}
};
int main(){
    int cells[32]={};
    for(int i=0;i<32;++i)cells[i]=i+10;
    Work iw{0,0,0};
    Cursor<std::input_iterator_tag> i{cells,&iw};
    auto i1=std::next(i);
    auto i2=std::next(i,6);
    auto iz=std::next(i,0);
    if(*i!=10||*i1!=11||*i2!=16||*iz!=10||iw.inc!=7||iw.dec||iw.add)return 1;
    Work fw{0,0,0};
    Cursor<std::forward_iterator_tag> f{cells+4,&fw};
    auto f1=std::next(f,9);
    auto fz=std::next(f,0);
    if(*f!=14||*f1!=23||*fz!=14||fw.inc!=9||fw.dec||fw.add)return 2;
    Work bw{0,0,0};
    Cursor<std::bidirectional_iterator_tag> b{cells+15,&bw};
    auto b1=std::next(b,5);
    auto b2=std::next(b,-8);
    auto bz=std::next(b,0);
    if(*b!=25||*b1!=30||*b2!=17||*bz!=25||bw.inc!=5||bw.dec!=8||bw.add)return 3;
    Work rw{0,0,0};
    Cursor<std::random_access_iterator_tag> r{cells+12,&rw};
    auto r1=std::next(r,14);
    auto r2=std::next(r,-7);
    auto rz=std::next(r,0);
    if(*r!=22||*r1!=36||*r2!=15||*rz!=22||rw.inc||rw.dec||rw.add!=2)return 4;

    const char chars[]="0123456789";
    const char* p=chars+4;
    static_assert(std::is_same<decltype(std::next(p)),const char*>::value);
    if(*std::next(p)!='5'||*std::next(p,-3)!='1'||std::next(p,0)!=p||*p!='4')return 5;
    const char* absent=nullptr;
    if(std::next(absent,0)!=nullptr||absent!=nullptr)return 6;
    const std::string text("title");
    auto c=text.begin();
    if(*std::next(c,3)!='l'||c!=text.begin())return 7;

    std::vector<unsigned> values{2u,4u,6u,8u};
    auto v=values.begin()+1;
    if(*std::next(v)!=6u||*std::next(v,-1)!=2u||std::next(v,3)!=values.end()||*v!=4u)return 8;
    const std::vector<unsigned>& cv=values;
    auto end=cv.end();
    if(*std::next(end,-2)!=6u||end!=cv.end())return 9;
    std::map<int,int> object;
    object.emplace(8,80);object.emplace(2,20);object.emplace(5,50);
    auto m=object.begin();
    if(std::next(m)->first!=5||m->first!=2)return 10;
    auto last=object.end();
    auto before=std::next(last,-1);
    if(before->first!=8||last!=object.end())return 11;
    const std::map<int,int>& co=object;
    auto cb=co.begin();
    if(std::next(cb,2)->first!=8||cb->first!=2)return 12;

    std::vector<bool> packed(17,false);
    packed[8]=true;
    auto bit=packed.begin();
    auto selected=std::next(bit,8);
    if(!*selected||*bit||bit!=packed.begin())return 13;
    *selected=false;
    if(packed[8]||packed[0]||packed[1])return 14;
    const std::vector<bool>& cp=packed;
    auto start=cp.begin();
    if(std::next(start,17)!=cp.end()||start!=cp.begin())return 15;
    return 42;
}
