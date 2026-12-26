#include "dispatch_execution.hpp"

#if !CXRT_NATIVE_WORKERS
#error "Actual Native selected frame fixture requires the Native profile"
#endif
using U=std::uint64_t;
using namespace cxrt;
using namespace cxrt::detail;
constexpr U participants=3;
constexpr U items=96;
static constinit thread_local unsigned tls=17;

struct Nested {
    unsigned owner;
    unsigned seen=0;
};
static int nested(void* p,U i) {
    auto& n=*static_cast<Nested*>(p);
    U serial=99;
    if (cxcrt_thread_id()!=n.owner || i!=n.seen || !dispatch_running ||
        !resolve_serial_dispatch_budget(99,0,serial) || serial!=1)
        return 1;
    ++n.seen;
    return 0;
}

struct Success {
    DispatchCounter entered{0};
    unsigned tids[participants]{};
    unsigned initial[participants]{};
    unsigned nested_calls[participants]{};
    unsigned char hits[items]{};
};
static bool await_three(DispatchCounter& entered) noexcept {
    for (unsigned p=0;p<1000000;++p) {
        if (entered.load_acquire()==participants)return true;
        cxcrt_thread_yield();
    }
    return false;
}
static int successful(void* p,U i) {
    auto& s=*static_cast<Success*>(p);
    U serial=99;
    if(!dispatch_running || !resolve_serial_dispatch_budget(99,0,serial) || serial!=1)
        return 1;
    serial=77;
    if(resolve_serial_dispatch_budget(99,2,serial) || serial!=77)
        return 2;
    if(i<participants) {
        s.tids[i]=cxcrt_thread_id();
        s.initial[i]=tls;
        U slot=0;
        if(!try_claim(s.entered,participants,slot)||!await_three(s.entered))return 3;
        Nested n{s.tids[i]};
        auto r=run_dispatch_frame(4,1,&nested,&n);
        if(!r || *r!=4 || n.seen!=4 || !dispatch_running)return 4;
        s.nested_calls[i]=n.seen;
        tls=100+static_cast<unsigned>(i);
    }
    s.hits[i]=1;
    return 0;
}

struct Failure {
    DispatchCounter entered{0};
    unsigned tids[participants]{};
    unsigned char hits[participants]{};
};
static int failing(void* p,U i) {
    auto& f=*static_cast<Failure*>(p);
    if(i>=participants)return 4;
    f.tids[i]=cxcrt_thread_id();
    f.hits[i]=1;
    U slot=0;
    if(!try_claim(f.entered,participants,slot)||!await_three(f.entered))return 5;
    if(i==1)throw 71;
    return 1;
}
static bool distinct(const unsigned* tids,unsigned caller) noexcept {
    unsigned seen_caller=0;
    for(U i=0;i<participants;++i) {
        if(!tids[i])return false;
        if(tids[i]==caller)++seen_caller;
        for(U j=0;j<i;++j)if(tids[i]==tids[j])return false;
    }
    return seen_caller==1;
}
int main() {
    const auto caller=cxcrt_thread_id();
    if(!caller || !dispatch_hardware_concurrency() || dispatch_running || tls!=17)
        return 1;
    U serial=99;
    if(!resolve_serial_dispatch_budget(0,0,serial)||serial!=0||
       !resolve_serial_dispatch_budget(1,7,serial)||serial!=1||
       resolve_serial_dispatch_budget(items,0,serial))
        return 2;
    auto zero=run_dispatch_frame(0,0,nullptr,nullptr);
    if(!zero||*zero!=0||dispatch_running)return 3;
    tls=99;
    Success s;
    auto result=run_dispatch_frame(items,participants,&successful,&s);
    if(!result||*result!=items||dispatch_running||!distinct(s.tids,caller))return 4;
    for(U i=0;i<items;++i)if(s.hits[i]!=1)return 5;
    for(U i=0;i<participants;++i) {
        if(s.nested_calls[i]!=4||s.initial[i]!=(s.tids[i]==caller?99u:17u))return 6;
        if(s.tids[i]==caller&&tls!=100+i)return 7;
    }
    Failure f;
    auto failed=run_dispatch_frame(items,participants,&failing,&f);
    if(failed||failed.error().kind!=DispatchFailure::callback_failed||
       failed.error().index!=0||dispatch_running||!distinct(f.tids,caller))return 8;
    for(U i=0;i<participants;++i)if(f.hits[i]!=1)return 9;
    return 42;
}
