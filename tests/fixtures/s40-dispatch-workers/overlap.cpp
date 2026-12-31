#include "dispatch_workers.hpp"
#include "dispatch_counter.hpp"

using cxrt::detail::DispatchWorkers;
using cxrt::detail::DispatchCounter;
using cxrt::detail::try_claim;
using cxrt::detail::record_failure;
using U=std::uint64_t;
constexpr U worker_count=3;
constexpr U item_count=96;
static constinit thread_local U tls_value=17;

struct Shared {
    DispatchCounter entered{0},ready{0},gate{0},claimed{0},drain_gate{0},next{0},failed{item_count};
    unsigned tids[worker_count]{};
    __UINTPTR_TYPE__ addresses[worker_count]{};
    U initial[worker_count]{},final[worker_count]{},counts[worker_count]{};
    unsigned char hits[item_count]{};
};
static void open_gate(DispatchCounter& gate) noexcept {
    U expected=0;
    while(expected==0&&!gate.compare_exchange_weak_release(expected,1)){}
}
static bool all_live(DispatchCounter& count) noexcept {
    for(unsigned poll=0;poll<1000000;++poll) {
        if(count.load_acquire()==worker_count)return true;
        cxcrt_thread_yield();
    }
    return false;
}
static void run_worker(void* argument) noexcept {
    auto& s=*static_cast<Shared*>(argument);
    U slot=0;
    if(!try_claim(s.entered,worker_count,slot))return;
    s.tids[slot]=cxcrt_thread_id();
    s.addresses[slot]=reinterpret_cast<__UINTPTR_TYPE__>(&tls_value);
    s.initial[slot]=tls_value;
    tls_value=100+slot;
    // Parent cannot release until every real worker is live in this
    // frame, and no worker can return while this gate remains closed.
    U marker=0;
    if(!try_claim(s.ready,worker_count,marker))return;
    while(!s.gate.load_acquire())cxcrt_thread_yield();
    U i=0;
    if(!try_claim(s.next,item_count,i))return;
    s.hits[i]=static_cast<unsigned char>(slot+1);
    ++s.counts[slot];
    if(!try_claim(s.claimed,worker_count,marker))return;
    // Each real owner has completed a unique claim before any is
    // allowed to drain the remaining shared work. No sleep.
    while(!s.drain_gate.load_acquire())cxcrt_thread_yield();
    while(try_claim(s.next,item_count,i)) {
        s.hits[i]=static_cast<unsigned char>(slot+1);
        ++s.counts[slot];
    }
    record_failure(s.failed,20-slot);
    s.final[slot]=tls_value;
}
int main() {
    const unsigned parent=cxcrt_thread_id();
    const auto parent_address=reinterpret_cast<__UINTPTR_TYPE__>(&tls_value);
    if(!parent||tls_value!=17)return 1;
    tls_value=99;
    Shared state;
    DispatchWorkers workers;
    if(workers.try_start(nullptr,&state)||workers.count()!=0)return 2;
    unsigned started=0;
    for(;started<worker_count;++started)
        if(!workers.try_start(&run_worker,&state))break;
    // Refused operations while other real join-owned handles exist
    // must not consume any lease or alter the accepted owner list.
    const bool invalid_preserved=!workers.try_start(nullptr,&state)
        && !cxcrt_join(nullptr) && workers.count()==started;
    const bool simultaneous=started==worker_count&&all_live(state.ready);
    open_gate(state.gate); // release even on failed launch / barrier
    const bool each_claimed=simultaneous&&all_live(state.claimed);
    open_gate(state.drain_gate);
    if(!workers.join_all()||workers.count()!=0)return 3;
    if(!simultaneous||!each_claimed||started!=worker_count||!invalid_preserved)return 4;
    if(!workers.join_all()||tls_value!=99)return 5;
    U total=0;
    for(U i=0;i<worker_count;++i) {
        if(!state.tids[i]||state.tids[i]==parent||state.addresses[i]==parent_address||
           state.initial[i]!=17||state.final[i]!=100+i||!state.counts[i])return 6;
        for(U j=0;j<i;++j)
            if(state.tids[i]==state.tids[j]||state.addresses[i]==state.addresses[j])return 7;
        total+=state.counts[i];
    }
    for(U i=0;i<item_count;++i)
        if(!state.hits[i]||state.hits[i]>worker_count)return 8;
    if(total!=item_count||state.next.load_relaxed()!=item_count||state.failed.load_acquire()!=18)return 9;
    return 42;
}
