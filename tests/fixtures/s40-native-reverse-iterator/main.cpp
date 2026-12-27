// SPDX-License-Identifier: Apache-2.0
#include <iterator>
#include <vector>
#include <map>
#include <type_traits>
#include <cstddef>

struct Work {int inc,dec,add,sub,diff;};
template<class Category> struct Cursor {
    using iterator_category=Category;
    using value_type=int;using reference=int&;using pointer=int*;
    using difference_type=std::ptrdiff_t;
    int* p;Work* work;
    int& operator*() const{return *p;}
    int* operator->()const{return p;}
    Cursor& operator++(){++work->inc;++p;return *this;}
    Cursor& operator--(){++work->dec;--p;return *this;}
    Cursor& operator+=(difference_type n){++work->add;p+=n;return *this;}
    Cursor& operator-=(difference_type n){++work->sub;p-=n;return *this;}
    Cursor operator+(difference_type n) const{Cursor t=*this;t+=n;return t;}
    Cursor operator-(difference_type n) const{Cursor t=*this;t-=n;return t;}
    difference_type operator-(const Cursor& other)const{++work->diff;return p-other.p;}
    bool operator==(const Cursor& other)const{return p==other.p;}
    bool operator!=(const Cursor& other)const{return p!=other.p;}
};

// Separate real derived wrapper exercises the same dependent base member
// and derived-reference/copy shapes as the actual JSON array adapter.
template<class Base> struct DerivedReverse : std::reverse_iterator<Base>{
    using Adapter=std::reverse_iterator<Base>;
    using difference_type=typename Adapter::difference_type;
    using reference=typename Base::reference;
    explicit DerivedReverse(const typename Adapter::iterator_type& it):Adapter(it){}
    explicit DerivedReverse(const Adapter& it):Adapter(it){}
    DerivedReverse operator++(int)&{return static_cast<DerivedReverse>(Adapter::operator++(1));}
    DerivedReverse& operator++(){return static_cast<DerivedReverse&>(Adapter::operator++());}
    DerivedReverse operator--(int)&{return static_cast<DerivedReverse>(Adapter::operator--(1));}
    DerivedReverse& operator--(){return static_cast<DerivedReverse&>(Adapter::operator--());}
    DerivedReverse& operator+=(difference_type n){return static_cast<DerivedReverse&>(Adapter::operator+=(n));}
    DerivedReverse operator+(difference_type n)const{return static_cast<DerivedReverse>(Adapter::operator+(n));}
    DerivedReverse operator-(difference_type n)const{return static_cast<DerivedReverse>(Adapter::operator-(n));}
    difference_type operator-(const DerivedReverse& other)const{return Adapter(*this)-Adapter(other);}
    reference operator[](difference_type n)const{return *(this->operator+(n));}
};
int main(){
    using RP=std::reverse_iterator<int*>;
    static_assert(std::is_same<RP::iterator_type,int*>::value);
    static_assert(std::is_same<RP::reference,int&>::value);
    static_assert(std::is_same<RP::pointer,int*>::value);
    static_assert(std::is_same<RP::difference_type,std::ptrdiff_t>::value);
    static_assert(std::is_same<RP::iterator_category,std::random_access_iterator_tag>::value);
    int a[12]={10,11,12,13,14,15,16,17,18,19,20,21};
    RP initial(a+12),rend(a);
    RP nil;
    if(nil.base()!=nullptr||initial.base()!=a+12||initial==rend||initial-rend!=-12)return 1;
    if(*initial!=21||initial[2]!=19||initial.operator->()!=a+11)return 2;
    auto displaced=initial+4;
    if(*displaced!=17||displaced-initial!=4||initial.base()!=a+12)return 3;
    displaced-=2;
    if(*displaced!=19||displaced.base()!=a+10)return 4;
    auto old=displaced++;
    if(*old!=19||*displaced!=18)return 5;
    --displaced;
    if(*displaced!=19)return 6;
    *displaced=99;
    if(a[9]!=99||a[8]!=18)return 7;
    const int* cp=a+12;
    std::reverse_iterator<const int*> cr(cp);
    static_assert(std::is_same<decltype(*cr),const int&>::value);
    if(*cr!=21||cr[2]!=99||cr.base()!=cp)return 8;

    std::vector<unsigned> v{2u,4u,6u,8u};
    std::reverse_iterator<decltype(v.begin())> rv(v.end());
    if(*rv!=8u||rv[2]!=4u||rv.base()!=v.end())return 9;
    *++rv=60u;
    if(v[2]!=60u||v[1]!=4u)return 10;
    std::map<int,int> m;
    m.emplace(2,20);m.emplace(5,50);m.emplace(8,80);
    using MR=std::reverse_iterator<std::map<int,int>::iterator>;
    static_assert(std::is_same<MR::iterator_category,std::bidirectional_iterator_tag>::value);
    MR rm(m.end()),stop(m.begin());
    if(rm->first!=8||rm->second!=80)return 11;
    auto previous=rm++;
    if(previous->first!=8||rm->first!=5)return 12;
    rm->second=51;++rm;
    if(rm->first!=2)return 13;
    ++rm;if(rm!=stop||rm.base()!=m.begin())return 14;
    --rm;if(rm->first!=2||m.find(5)->second!=51)return 15;

    using B=Cursor<std::bidirectional_iterator_tag>;
    Work bw{0,0,0,0,0};
    std::reverse_iterator<B> rb(B{a+5,&bw});
    if(*rb!=14||rb.base().p!=a+5)return 16;
    ++rb;if(*rb!=13)return 17;
    --rb;if(rb.operator->()!=a+4)return 18;
    auto saved=rb++;
    if(*saved!=14||rb.base().p!=a+4||bw.inc!=1||bw.dec!=6||bw.add||bw.sub||bw.diff)return 19;

    using R=Cursor<std::random_access_iterator_tag>;
    Work rw{0,0,0,0,0};
    std::reverse_iterator<R> rr(R{a+9,&rw});
    rr+=3;rr-=2;
    auto plus=rr+2;auto minus=rr-1;
    if(plus-minus!=3||*plus!=15||*minus!=18||rr[1]!=16||rr.base().p!=a+8)return 20;
    if(rw.inc||rw.dec!=3||rw.add!=2||rw.sub!=3||rw.diff!=1)return 21;

    Work dw{0,0,0,0,0};
    DerivedReverse<B> d(B{a+10,&dw});
    auto d0=d++;
    if(d0.base().p!=a+10||d.base().p!=a+9)return 22;
    if(&++d!=&d||d.base().p!=a+8)return 23;
    --d;auto d1=d--;
    if(d1.base().p!=a+9||d.base().p!=a+10)return 24;
    if(&(d+=2)!=&d||d.base().p!=a+8)return 25;
    auto dplus=d+1;auto dminus=d-1;
    if(dplus-dminus!=2||d[0]!=17||d.base().p!=a+8)return 26;
    if(dw.inc!=2||dw.dec!=3||dw.add!=1||dw.sub!=3||dw.diff!=1)return 27;
    return 42;
}
