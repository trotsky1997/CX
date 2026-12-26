#include "dispatch_counter.hpp"

using cxrt::detail::DispatchCounter;
using cxrt::detail::try_claim;
using cxrt::detail::record_failure;
using U=std::uint64_t;

int main() {
    constexpr U max=static_cast<U>(-1);
    DispatchCounter next(0),failed(256);
    U output=99;
    for(U i=0;i<256;++i) {
        if(!try_claim(next,256,output)||output!=i)return 1;
        if(next.load_relaxed()!=i+1)return 2;
        if(failed.load_acquire()!=256)return 3;
    }
    output=99;
    if(try_claim(next,256,output)||output!=99||next.load_relaxed()!=256)return 4;
    for(U i=256;i>0;--i) {
        record_failure(failed,i-1);
        if(failed.load_acquire()!=i-1)return 5;
        record_failure(failed,i); // greater value must not replace smallest
        record_failure(failed,i-1); // equal value must not mutate
        if(failed.load_acquire()!=i-1)return 6;
    }
    DispatchCounter near(max-2);
    if(!try_claim(near,max,output)||output!=max-2)return 7;
    if(!try_claim(near,max,output)||output!=max-1)return 8;
    output=99;
    if(try_claim(near,max,output)||output!=99||near.load_relaxed()!=max)return 9;
    DispatchCounter empty(0);
    if(try_claim(empty,0,output)||output!=99||empty.load_relaxed()!=0)return 10;
    DispatchCounter raw(5);
    U expected=3;
    if(raw.compare_exchange_weak_relaxed(expected,6)||expected!=5||raw.load_relaxed()!=5)return 11;
    // The weak primitive may fail spuriously; bounded success attempts
    // preserve expected semantics instead of requiring one weak try.
    bool succeeded=false;
    for(unsigned retry=0;retry<16;++retry) {
        if(raw.compare_exchange_weak_relaxed(expected,6)){succeeded=true;break;}
        if(expected!=5)return 12;
    }
    if(!succeeded||expected!=5||raw.load_acquire()!=6)return 13;
    expected=3;
    if(raw.compare_exchange_weak_release(expected,7)||expected!=6||raw.load_acquire()!=6)return 14;
    succeeded=false;
    for(unsigned retry=0;retry<16;++retry) {
        if(raw.compare_exchange_weak_release(expected,7)){succeeded=true;break;}
        if(expected!=6)return 15;
    }
    if(!succeeded||expected!=6||raw.load_acquire()!=7)return 16;
    return 42;
}
