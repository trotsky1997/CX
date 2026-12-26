// SPDX-License-Identifier: Apache-2.0
#include <cx/core/bounded_buffer.hpp>
#include <cassert>
#include <cstdio>
static_assert(sizeof(cx::BoundedBufferBlock<4>)==sizeof(cx::ScalarBufferStorage));
struct Ledger {
    using Block=cx::BoundedBufferBlock<7>;
    unsigned a=0,d=0,reject=0,roll=0; int mode=0;
    Block* acquire(){
        if(mode==1){++reject;return nullptr;}
        auto* p=new Block;++a;
        if(mode==2){delete p;++d;++roll;throw 9;}
        return p;
    }
    void release(Block* p) noexcept{delete p;++d;}
};
int main(){
    using Buffer=cx::BoundedBuffer<7,Ledger>;
    Ledger a,b;
    int value=77;
    {
        Buffer x(a),y(b);
        assert(x.capacity()==7 && x.empty());
        assert(!x.read(0,value)&&value==77&&!x.write(0,1)&&!x.resize(8)&&a.a==0);
        a.mode=1;assert(!x.resize(1)&&x.empty()&&a.reject==1);
        a.mode=2;try{(void)x.append(1);assert(false);}catch(int code){assert(code==9);}
        assert(x.empty()&&a.a==1&&a.d==1&&a.roll==1);
        a.mode=0;assert(x.resize(7,4)&&!x.append(5)&&!x.resize(8));
        for(unsigned i=0;i<7;++i)assert(x.read(i,value)&&value==4);
        assert(x.write(6,99)&&x.read(6,value)&&value==99);
        assert(x.resize(2)&&!x.read(6,value)&&value==99);
        assert(x.resize(7,42)&&x.read(6,value)&&value==42);
        x.clear();assert(x.empty()&&x.append(42)&&a.a==2);
        assert(y.append(3));
        y=static_cast<Buffer&&>(x);
        assert(x.empty()&&&y.resource()==&a&&b.a==1&&b.d==1);
        y=static_cast<Buffer&&>(y);
        assert(y.read(0,value)&&value==42);
        assert(x.append(6)&&a.a==3);
        x.reset();x.reset();assert(a.d==2&&y.size()==1);
    }
    assert(a.a==3&&a.d==3&&b.a==1&&b.d==1&&a.reject==1&&a.roll==1);
    cx::HeapResource<cx::BoundedBufferBlock<1>> heap;
    cx::BoundedBuffer<1,decltype(heap)> one(heap);
    assert(one.resize(1,42)&&!one.append(5)&&one.read(0,value)&&value==42);
    std::puts("CORE_BOUNDED_BUFFER_UNIT_PASS allocated=4 released=4 rejected=1 rollbacks=1");
}
