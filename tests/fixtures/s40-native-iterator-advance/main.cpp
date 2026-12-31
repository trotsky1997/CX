// SPDX-License-Identifier: Apache-2.0
#include <iterator>
#include <vector>
#include <map>
#include <string>
#include <cstddef>

struct Work { int inc; int dec; int add; };

template<class Category>
struct Counted {
    using difference_type=std::ptrdiff_t;
    using value_type=int;
    using pointer=int*;
    using reference=int&;
    using iterator_category=Category;
    int* current;
    Work* work;
    int& operator*() const { return *current; }
    Counted& operator++() { ++work->inc; ++current; return *this; }
    Counted& operator--() { ++work->dec; --current; return *this; }
    Counted& operator+=(difference_type n) { ++work->add; current+=n; return *this; }
};

int main(int argc,char**) {
    int cells[32]={};
    for(int i=0;i<32;++i) cells[i]=100+i;
    Work inputWork{0,0,0};
    if (argc==2) {
        Counted<std::input_iterator_tag> invalid{cells,&inputWork};
        std::advance(invalid,-1); // required negative contract refusal
        return 99;
    }

    Counted<std::input_iterator_tag> input{cells,&inputWork};
    std::advance(input,5);
    std::advance(input,static_cast<std::ptrdiff_t>(2));
    std::advance(input,0);
    if(*input!=107||inputWork.inc!=7||inputWork.dec!=0||inputWork.add!=0)return 1;

    Work forwardWork{0,0,0};
    Counted<std::forward_iterator_tag> forward{cells,&forwardWork};
    std::advance(forward,static_cast<std::ptrdiff_t>(13));
    std::advance(forward,0);
    if(*forward!=113||forwardWork.inc!=13||forwardWork.dec!=0||forwardWork.add!=0)return 2;

    Work reverseWork{0,0,0};
    Counted<std::bidirectional_iterator_tag> reverse{cells+6,&reverseWork};
    std::advance(reverse,11);
    if(*reverse!=117)return 3;
    std::advance(reverse,static_cast<std::ptrdiff_t>(-7));
    std::advance(reverse,0);
    if(*reverse!=110||reverseWork.inc!=11||reverseWork.dec!=7||reverseWork.add!=0)return 4;

    Work randomWork{0,0,0};
    Counted<std::random_access_iterator_tag> random{cells,&randomWork};
    std::advance(random,29);
    if(*random!=129)return 5;
    std::advance(random,static_cast<std::ptrdiff_t>(-17));
    std::advance(random,0);
    if(*random!=112||randomWork.inc!=0||randomWork.dec!=0||randomWork.add!=2)return 6;

    const char chars[]="0123456789";
    const char* text=chars;
    std::advance(text,8);
    if(*text!='8')return 7;
    std::advance(text,static_cast<std::ptrdiff_t>(-5));
    if(*text!='3')return 8;
    const char* absent=nullptr;
    std::advance(absent,0);
    if(absent!=nullptr)return 9;
    const std::string owned("semantic");
    auto ch=owned.begin();
    std::advance(ch,4);
    if(*ch!='n')return 10;
    std::advance(ch,-2);
    if(*ch!='m')return 11;

    std::vector<int> values{11,22,33,44,55};
    auto v=values.begin();
    std::advance(v,4);
    if(*v!=55)return 12;
    std::advance(v,-3);
    if(*v!=22)return 13;
    std::advance(v,static_cast<std::ptrdiff_t>(4));
    if(v!=values.end())return 14;
    std::advance(v,-5);
    if(v!=values.begin())return 15;

    std::map<int,int> object;
    object.emplace(7,70);object.emplace(1,10);object.emplace(4,40);object.emplace(9,90);
    auto m=object.begin();
    std::advance(m,2);
    if(m->first!=7||m->second!=70)return 16;
    std::advance(m,-1);
    if(m->first!=4||m->second!=40)return 17;
    m=object.end();
    std::advance(m,-3);
    if(m->first!=4)return 18;
    std::advance(m,3);
    if(m!=object.end())return 19;

    std::vector<bool> packed(24,false);
    packed[8]=true;packed[16]=true;
    auto bit=packed.begin();
    std::advance(bit,8);
    if(!*bit)return 20;
    *bit=false;
    std::advance(bit,8);
    if(!*bit||packed[8]||!packed[16])return 21;
    const std::vector<bool>& constPacked=packed;
    auto cbit=constPacked.cbegin();
    std::advance(cbit,static_cast<std::ptrdiff_t>(16));
    if(!*cbit)return 22;
    std::advance(cbit,8);
    if(cbit!=constPacked.cend())return 23;
    return 42;
}
