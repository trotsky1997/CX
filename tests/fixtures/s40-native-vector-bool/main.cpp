// SPDX-License-Identifier: Apache-2.0
#include <vector>
#include <algorithm>
#include <iterator>
#include <utility>
#include <stdexcept>
using V=std::vector<bool>;
static_assert(__is_same(V::value_type,bool));
static_assert(__is_same(V::const_reference,bool));
static_assert(!__is_same(V::reference,bool&));
static_assert(__is_same(V::pointer,void));
static_assert(__is_same(std::iterator_traits<V::iterator>::value_type,bool));
static_assert(__is_same(std::iterator_traits<V::const_iterator>::reference,bool));
static_assert(__is_same(std::iterator_traits<V::iterator>::reference,V::reference));
static_assert(__is_same(std::iterator_traits<V::iterator>::pointer,void));
static_assert(noexcept(V(std::declval<V&&>())));
static_assert(noexcept(std::declval<V&>()=std::declval<V&&>()));

static bool materialize(const V::reference& proxy) noexcept {
    // Actual JSON BoolRef conversion shape.
    return static_cast<bool>(proxy);
}
static int failure_only(){
    V retained(9,false);
    retained[0]=true;retained[8]=true;
    const auto old_capacity=retained.capacity();
    bool failed=false;
    // 32 MiB packed byte request under the task-local 16 MiB address
    // space limit set by the observer. No successful huge allocation.
    try { retained.reserve(268435456ul); }
    catch(const std::bad_alloc&) { failed=true; }
    if(!failed||retained.size()!=9||retained.capacity()!=old_capacity||
       !retained[0]||retained[1]||!retained[8])return 21;
    retained[1]=true;
    if(std::count(retained.cbegin(),retained.cend(),true)!=3)return 22;
    return 42;
}
int main(int argc,char**){
    if(argc>1)return failure_only();
    V empty;
    if(!empty.empty()||empty.size()!=0||empty.capacity()!=0||
       empty.begin()!=empty.end()||empty.cbegin()!=empty.cend())return 1;

    // First two actual allocations have 129 and 130 packed bytes.
    // Observer measures physical mmap extents, not sizeof(bool)*count.
    {
        V packed(1025,false);
        V adjacent(1033,true);
        if(packed.size()!=1025||packed.capacity()!=1032||
           adjacent.size()!=1033||adjacent.capacity()!=1040)return 2;
        packed[0]=true;packed[7]=true;packed[8]=true;
        packed[63]=true;packed[64]=true;packed[1024]=true;
        if(packed[1]||packed[6]||packed[9]||packed[62]||packed[65]||packed[1023])return 3;
        adjacent[8]=false;
        if(!adjacent[7]||adjacent[8]||!adjacent[9]||!adjacent[1032])return 4;
        const V& view=packed;
        unsigned truths=0;
        for(const bool bit:view)if(bit)++truths;
        if(truths!=6||std::count(view.cbegin(),view.cend(),true)!=6)return 5;
        auto first=std::find(packed.begin(),packed.end(),true);
        if(first!=packed.begin()||!materialize(*first))return 6;
        auto missing=std::find(view.begin(),view.end(),false);
        auto second=view.begin();++second;
        if(missing!=second||*missing)return 7;
        V::const_iterator converted=packed.begin();
        if(converted!=view.begin()||!*converted)return 8;
        // Real proxy assignment materializes the source bit; the
        // neighboring bit in the same packed byte remains unchanged.
        packed[7]=packed[8];
        const auto proxy=packed[7];proxy=false;
        if(packed[7]||!packed[8]||packed[6])return 9;
        packed[7].flip();
        if(!packed[7]||!packed[8]||packed[6])return 10;
        std::fill(packed.begin(),packed.end(),false);
        if(std::count(packed.begin(),packed.end(),true)!=0)return 11;
    }

    V flags;
    for(unsigned i=0;i<257;++i)flags.push_back(i%3==0);
    if(flags.size()!=257||flags.capacity()<257)return 12;
    for(unsigned i=0;i<257;++i)if(static_cast<bool>(flags[i])!=(i%3==0))return 13;
    const auto old_capacity=flags.capacity();
    flags.resize(65);
    flags.resize(130,false);
    if(flags.capacity()!=old_capacity||flags.size()!=130)return 14;
    for(unsigned i=0;i<65;++i)if(static_cast<bool>(flags[i])!=(i%3==0))return 15;
    for(unsigned i=65;i<130;++i)if(flags[i])return 16;
    flags.resize(7);
    flags.resize(9,true);
    if(!flags[7]||!flags[8]||flags[6]!=(6%3==0))return 17;
    flags.assign(63,true);
    if(flags.size()!=63||std::count(flags.begin(),flags.end(),true)!=63)return 18;
    flags.clear();
    if(!flags.empty()||flags.capacity()!=old_capacity)return 19;

    // Actual parser stack and initializer-list shape.
    V stack{true,false,true};
    if(stack.size()!=3||!stack.front()||!stack.back())return 23;
    stack.pop_back();
    if(stack.back())return 24;
    stack.push_back(true);
    if(!stack.back()||stack.size()!=3)return 25;
    stack={false,true,false,true};
    if(stack.size()!=4||stack[0]||!stack[1]||stack[2]||!stack[3])return 26;
    V copy=stack;
    stack[1]=false;
    if(!copy[1]||stack[1])return 27;
    V assigned(9,true);
    assigned=copy;
    assigned=assigned;
    if(assigned.size()!=4||assigned[0]||!assigned[1]||assigned[2]||!assigned[3])return 28;
    V moved(std::move(assigned));
    if(moved.size()!=4||!moved[1]||!assigned.empty())return 29;
    assigned=std::move(moved);
    if(assigned.size()!=4||!assigned[3]||!moved.empty())return 30;
    moved.reserve(65);
    moved.resize(65,true);
    assigned.swap(moved);
    if(assigned.size()!=65||!assigned[64]||moved.size()!=4||!moved[3])return 31;

    // Actual identifier-table growth shape, not a hash implementation.
    V name_marks;
    const unsigned ids[]={1,33,129,257};
    for(unsigned id:ids){
        name_marks.resize(id+1,false);
        if(name_marks[id])return 32;
        name_marks[id]=true;
    }
    for(unsigned i=0;i<name_marks.size();++i){
        const bool marked=i==1||i==33||i==129||i==257;
        if(static_cast<bool>(name_marks[i])!=marked)return 33;
    }
    // Existing actual compiler users own nested bit vectors.
    std::vector<V> nested;
    nested.push_back(copy);
    nested.push_back(std::move(name_marks));
    if(nested.size()!=2||!nested[0][1]||!nested[1][257]||!name_marks.empty())return 34;
    copy[1]=false;
    if(!nested[0][1])return 35;

    bool range=false,length=false;
    try {(void)assigned.at(assigned.size());}
    catch(const std::out_of_range&) {range=true;}
    const auto size_before=assigned.size(),cap_before=assigned.capacity();
    try {assigned.reserve(assigned.max_size()+1);}
    catch(const std::length_error&) {length=true;}
    if(!range||!length||assigned.size()!=size_before||
       assigned.capacity()!=cap_before||!assigned[64])return 36;
    return 42;
}
