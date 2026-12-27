#include "dispatch_budget.hpp"
using U=std::uint64_t;
using namespace cxrt;
using namespace cxrt::detail;
constexpr U top=18446744073709551615ull;
extern "C" bool cxrt_dispatch_type_identity() noexcept;
static bool requested(U count,std::int32_t value,bool accepted,U expected) noexcept {
    U out=77;
    return dispatch_requested_budget(count,value,out)==accepted &&
        out==(accepted?expected:77);
}
int main() {
    if(!cxrt_dispatch_type_identity())return 1;
    DispatchResult done{top};
    DispatchResult invalid{std::unexpected(DispatchError{DispatchFailure::invalid_action,top})};
    DispatchResult callback{std::unexpected(DispatchError{DispatchFailure::callback_failed,top-1})};
    if(!done||*done!=top||invalid||invalid.error().kind!=DispatchFailure::invalid_action||
       invalid.error().index!=top||callback||callback.error().kind!=DispatchFailure::callback_failed||
       callback.error().index!=top-1)return 2;
    if(!requested(0,1,true,0)||!requested(1,2147483647,true,1)||
       !requested(top,1,true,1)||!requested(top,2147483647,true,2147483647ull)||
       !requested(2,3,true,2)||!requested(3,3,true,3)||
       !requested(top,0,false,0)||!requested(top,-1,false,0)||
       !requested(top,(-2147483647-1),false,0))return 3;
    return 42;
}
