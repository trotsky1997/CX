// SPDX-License-Identifier: Apache-2.0
#include <cx/core/resource.hpp>
#include <cassert>
#include <iostream>
#include <type_traits>
#include <utility>

struct Ledger {
    unsigned allocations=0,releases=0,rejected=0,rollbacks=0;
    int* acquire(int value) {
        if(value==-1){++rejected;return nullptr;}
        int* p=new int(value);++allocations;
        if(value==-2){delete p;++releases;++rollbacks;throw 7;}
        return p;
    }
    void release(int* p) noexcept {delete p;++releases;}
};
using Owner=cx::ResourceOwner<int,Ledger>;
static_assert(!std::is_copy_constructible_v<Owner>);
static_assert(std::is_nothrow_move_constructible_v<Owner>);
static_assert(std::is_nothrow_move_assignable_v<Owner>);
template<class T> concept TemporaryBorrow=requires(T value){std::move(value).get();};
static_assert(!TemporaryBorrow<Owner>);

int main() {
    Ledger a,b;
    {
        Owner first(a),second(b);
        assert(first.empty() && &first.resource()==&a);
        assert(first.replace(19)&&second.replace(23));
        const auto old=first.get();
        assert(!first.replace(-1)&&first.get()==old&&*old==19);
        bool threw=false;try{(void)first.replace(-2);}catch(int code){threw=code==7;}
        assert(threw&&first.get()==old&&*old==19&&a.allocations==2&&a.releases==1);
        const auto allocations=a.allocations+b.allocations;
        second=std::move(first);
        assert(first.empty() && &first.resource()==&a && &second.resource()==&a&&second.get()==old);
        assert(a.allocations+b.allocations==allocations&&b.releases==1);
        second=std::move(second);
        assert(second.get()==old);
        assert(first.replace(31));
        second.reset();second.reset();
        assert(second.empty()&&a.releases==2);
    }
    assert(a.allocations==3&&a.releases==3&&b.allocations==1&&b.releases==1&&a.rejected==1&&a.rollbacks==1);
    cx::ScalarSlotResource x,y;
    {
        cx::ResourceOwner<int,cx::ScalarSlotResource> one(x),two(y);
        assert(one.replace(5)&&two.replace(8));
        auto address=one.get();
        assert(!one.replace(6)&&*address==5&&x.occupied());
        two=std::move(one);
        assert(one.empty()&&!y.occupied()&&x.occupied()&&two.get()==address && &two.resource()==&x);
        two.reset();assert(!x.occupied()&&two.replace(42)&&two.get()==address&&*two.get()==42);
    }
    assert(!x.occupied()&&!y.occupied());
    cx::HeapResource<int> heap;
    cx::ResourceOwner<int,cx::HeapResource<int>> own(heap);
    assert(own.replace(42)&&*own.get()==42);own.reset();assert(own.empty());
    std::cout<<"CORE_RESOURCE_OWNER_UNIT_PASS allocations="<<a.allocations+b.allocations
             <<" releases="<<a.releases+b.releases<<" rejected="<<a.rejected
             <<" rollbacks="<<a.rollbacks<<" live=0\n";
}
