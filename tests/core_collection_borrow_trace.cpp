// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <deque>
#include <limits>
#include <span>
#include <type_traits>
#include <vector>
#if defined(CX_TEST_IMPORT_CORE)
import cx.core;
#else
#include <cx/core.hpp>
#endif
using Index=cx::Bounded<std::int64_t,-5,8>;
struct Ledger {
    std::array<int,12> destroyed{};
    unsigned used=0,constructed=0,live=0;
};
struct Immovable {
    Ledger& l;const int id;
    Immovable(Ledger& ledger,int n) noexcept:l(ledger),id(n){++l.live;++l.constructed;}
    ~Immovable() noexcept {l.destroyed[l.used++]=id;--l.live;}
    Immovable(const Immovable&)=delete;Immovable(Immovable&&)=delete;
};
using Queue=cx::Ring<Immovable,4>;
template<class C,class I>concept borrow_member=requires(C&& c,I i){std::forward<C>(c).try_at(i);};
template<class C,class I>concept borrow_dynamic=requires(C&& c,I i){cx::try_at(std::forward<C>(c),i);};
template<class C,class I>concept force_narrow=requires(C& c,I i){c.template try_at<std::uint8_t>(i);};
static_assert(borrow_member<Queue&,Index>&&borrow_member<const Queue&,Index>);
static_assert(!borrow_member<Queue&&,Index>&&!borrow_member<const Queue&&,Index>);
static_assert(!borrow_member<Queue&,bool>&&!borrow_member<Queue&,double>);
static_assert(!force_narrow<Queue,int>);
static_assert(!borrow_dynamic<std::vector<int>&&,Index>);
static_assert(!borrow_dynamic<std::vector<bool>&,Index>);
static_assert(borrow_dynamic<std::span<int>,Index>);
static_assert(borrow_dynamic<const std::deque<int>&,Index>);

int main(){
    Ledger ledger;
    {
        Queue q;
        for(int i=1;i<=4;++i)assert(q.try_emplace(ledger,i));
        auto retained=q.try_at(*Index::make(2));assert(retained&&retained->get().id==3);
        const auto* address=&retained->get();
        assert(!q.try_emplace(ledger,9)&&ledger.constructed==4);
        assert(q.discard_front()&&q.discard_front());
        assert(ledger.destroyed[0]==1&&ledger.destroyed[1]==2);
        assert(q.try_emplace(ledger,5)&&q.try_emplace(ledger,6));
        for(std::int64_t i=-5;i<=8;++i){
            auto found=q.try_at(*Index::make(i));
            assert(bool(found)==(i>=0&&i<4));
            if(found)assert(found->get().id==i+3);
        }
        assert(&q.try_at(*Index::make(0))->get()==address);
        const auto& cq=q;
        assert(&cq.try_front()->get()==address);
        assert(!cq.try_at(std::numeric_limits<std::uint64_t>::max()));
        q.clear();assert(ledger.live==0&&ledger.used==6);
        for(unsigned i=0;i<6;++i)assert(ledger.destroyed[i]==static_cast<int>(i+1));
        assert(q.try_emplace(ledger,7)&&q.discard_front()&&q.empty());
        assert(ledger.destroyed[6]==7);
    }
    assert(ledger.live==0&&ledger.constructed==7&&ledger.used==7);
    std::array<int,8> items{10,11,12,13,14,15,16,17};
    const auto& constant=items;
    unsigned checks=0;
    for(int n=-2;n<=10;++n){
        auto ref=cx::try_at(items,n);auto ro=cx::try_at(constant,n);
        ++checks;assert(bool(ref)==(n>=0&&n<8)&&bool(ref)==bool(ro));
        if(ref){assert(&ref->get()==items.data()+n);assert(&ro->get()==items.data()+n);}
        else assert(ref.error().operation_id()==cx::CoreOperation::try_at);
        for(int count=-2;count<=10;++count){
            auto part=cx::slice(items,n,count);++checks;
            bool valid=n>=0&&count>=0&&n+count<=8;
            assert(bool(part)==valid);
            if(part){assert(part->size()==static_cast<std::size_t>(count));assert(part->data()==items.data()+n);}
            else assert(part.error().operation_id()==cx::CoreOperation::slice);
        }
    }
    std::deque<int> queue{4,5,6};
    auto checked=*Index::make(2);
    assert(&cx::try_at(queue,checked)->get()==&queue[2]);
    queue.pop_back();assert(!cx::try_at(queue,checked)); // index is revalidated, not a retained borrow
    auto borrow=cx::try_at(std::span<int>(items),*Index::make(3));
    assert(&borrow->get()==items.data()+3);borrow->get()=99;assert(items[3]==99);
    std::printf("collection borrows: fifo-destroyed=%u wrapped-stable=1 range-endpoints=%u borrowed-span=1\n",ledger.used,checks);
}
