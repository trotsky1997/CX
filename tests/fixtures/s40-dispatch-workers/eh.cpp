#include "dispatch_workers.hpp"
#include "dispatch_counter.hpp"

using cxrt::detail::DispatchWorkers;
using cxrt::detail::DispatchCounter;
using cxrt::detail::try_claim;
using U=std::uint64_t;
constexpr U worker_count=3;
static constinit thread_local U tls_value=31;
// Actual Native runtime TLS teardown registration, not a fake
// user-side callback after joining. The callback arguments outlive join.
extern "C" int __cxa_thread_atexit(void (*)(void*),void*,void*) noexcept;
extern "C" void* __dso_handle;
struct Shared {
    DispatchCounter entered{0},ready{0},throw_gate{0},caught{0},catch_gate{0};
    unsigned tids[worker_count]{};
    U payload[worker_count]{},cleanup[worker_count]{},tls_after[worker_count]{};
};
static void open_gate(DispatchCounter& gate) noexcept {
    U expected=0;
    while(expected==0&&!gate.compare_exchange_weak_release(expected,1)){}
}
static bool all_live(DispatchCounter& entered) noexcept {
    for(unsigned poll=0;poll<1000000;++poll) {
        if(entered.load_acquire()==worker_count)return true;
        cxcrt_thread_yield();
    }
    return false;
}
static void cleanup(void* p) noexcept {
    auto* value=static_cast<U*>(p);
    *value=tls_value;
}
static void worker(void* argument) noexcept {
    auto& s=*static_cast<Shared*>(argument);
    U slot=0;
    try {
        if(!try_claim(s.entered,worker_count,slot))return;
        s.tids[slot]=cxcrt_thread_id();
        if(tls_value!=31)return;
        tls_value=1000+slot;
        if(__cxa_thread_atexit(&cleanup,&s.cleanup[slot],&__dso_handle))return;
        // All actual worker try frames must be live simultaneously.
        U marker=0;
        if(!try_claim(s.ready,worker_count,marker))return;
        while(!s.throw_gate.load_acquire())cxcrt_thread_yield();
        throw static_cast<int>(70+slot);
    } catch (int caught) {
        U caught_slot=0;
        if(!try_claim(s.caught,worker_count,caught_slot))return;
        // Keep each actual catch frame active until all workers catch.
        while(!s.catch_gate.load_acquire())cxcrt_thread_yield();
        s.payload[slot]=static_cast<U>(caught);
        s.tls_after[slot]=tls_value;
    }
}
int main() {
    const auto parent=cxcrt_thread_id();
    if(!parent||tls_value!=31)return 1;
    tls_value=99;
    Shared state;
    DispatchWorkers workers;
    bool all_entered=false,all_caught=false,parent_caught=false;
    unsigned started=0;
    try {
        // The parent also has an active real frame during worker EH.
        for(;started<worker_count;++started)
            if(!workers.try_start(&worker,&state))break;
        if(started==worker_count)all_entered=all_live(state.ready);
        open_gate(state.throw_gate);
        if(all_entered)all_caught=all_live(state.caught);
        open_gate(state.catch_gate);
        if(!workers.join_all()||workers.count()!=0)return 2;
        if(started!=worker_count||!all_entered||!all_caught)return 3;
        throw 42;
    } catch (int value) {
        parent_caught=value==42;
    }
    if(!parent_caught||tls_value!=99)return 4;
    for(U i=0;i<worker_count;++i) {
        if(!state.tids[i]||state.tids[i]==parent||state.payload[i]!=70+i||
           state.tls_after[i]!=1000+i||state.cleanup[i]!=1000+i)return 5;
        for(U j=0;j<i;++j)if(state.tids[i]==state.tids[j])return 6;
    }
    return 42;
}
