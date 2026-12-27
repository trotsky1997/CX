// SPDX-License-Identifier: Apache-2.0
#include <iterator>
#include <vector>
#include <map>
#include <forward_list>
#include <type_traits>
#include <cstddef>
#include <utility>

struct Work{int inc,sub;};
template<class Category> struct Cursor {
    using iterator_category=Category;
    using difference_type=std::ptrdiff_t;
    using pointer=int*;using value_type=int;using reference=int&;
    int* p;Work* work;
    Cursor& operator++(){++work->inc;++p;return *this;}
    difference_type operator-(const Cursor& other)const{++work->sub;return p-other.p;}
    bool operator==(const Cursor& other)const{return p==other.p;}
    bool operator!=(const Cursor& other)const{return p!=other.p;}
};
int main(){
    int cells[32]={};
    Work iw{0,0};
    using Input=Cursor<std::input_iterator_tag>;
    Input i{cells,&iw},ie{cells+7,&iw};
    if(std::distance(i,ie)!=7||std::distance(i,i)!=0||i.p!=cells||ie.p!=cells+7||iw.inc!=7||iw.sub)return 1;
    Work fw{0,0};
    using Forward=Cursor<std::forward_iterator_tag>;
    Forward f{cells+3,&fw},fe{cells+14,&fw};
    if(std::distance(f,fe)!=11||std::distance(fe,fe)!=0||f.p!=cells+3||fe.p!=cells+14||fw.inc!=11||fw.sub)return 2;
    Work bw{0,0};
    using Bidir=Cursor<std::bidirectional_iterator_tag>;
    Bidir b{cells+5,&bw},be{cells+10,&bw};
    if(std::distance(b,be)!=5||std::distance(b,b)!=0||b.p!=cells+5||be.p!=cells+10||bw.inc!=5||bw.sub)return 3;
    Work rw{0,0};
    using Random=Cursor<std::random_access_iterator_tag>;
    Random r{cells+9,&rw},re{cells+22,&rw},left{cells,&rw};
    if(std::distance(r,re)!=13||std::distance(r,left)!=-9||std::distance(r,r)!=0||r.p!=cells+9||re.p!=cells+22||rw.inc||rw.sub!=2)return 4;

    const char chars[]="abcdef";
    const char* p=chars+2;
    static_assert(std::is_same<decltype(std::distance(p,p)),std::ptrdiff_t>::value);
    if(std::distance(chars+0,p)!=2||std::distance(p,chars+0)!=-2||std::distance(p,p)!=0)return 5;
    const char* absent=nullptr;
    if(std::distance(absent,absent)!=0)return 6;
    std::map<int,int> ordered;
    ordered.emplace(8,80);ordered.emplace(1,10);ordered.emplace(5,50);
    auto m=ordered.begin();
    if(std::distance(m,ordered.end())!=3||m->first!=1||std::distance(m,m)!=0)return 7;
    const std::map<int,int>& constMap=ordered;
    if(std::distance(constMap.begin(),constMap.end())!=3)return 8;
    std::forward_list<int> forward;
    forward.push_front(3);forward.push_front(2);forward.push_front(1);
    auto start=forward.begin();
    if(std::distance(start,forward.end())!=3||*start!=1)return 9;
    std::vector<bool> packed(17,false);packed[8]=true;
    auto bit=packed.begin();
    if(std::distance(bit,packed.end())!=17||bit!=packed.begin()||!packed[8])return 10;

    // Genuine ordered-map storage shape and the two original extent
    // expressions; no claim of vendor range erase or emplace_back.
    using Entry=std::pair<const int,int>;
    std::vector<Entry> entries;
    for(int j=0;j<12;++j)entries.push_back(Entry{j,j*4});
    auto first=entries.begin()+3;
    auto last=entries.begin()+8;
    const auto elements_affected=std::distance(first,last);
    const auto offset=std::distance(entries.begin(),first);
    if(elements_affected!=5||offset!=3||first->first!=3||last->first!=8||entries.size()!=12)return 11;
    if(std::distance(last,first)!=-5||std::distance(first,first)!=0||std::distance(entries.begin(),entries.end())!=12)return 12;
    for(int j=0;j<12;++j)if(entries[j].first!=j||entries[j].second!=j*4)return 13;
    return 42;
}
