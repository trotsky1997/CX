#include <expected>
#include "dispatch_error.hpp"
using cxrt::DispatchFailure;
using cxrt::DispatchError;
using Result=std::expected<std::uint64_t,DispatchError>;
using Unit=std::expected<void,DispatchError>;

static Result finish(std::uint64_t count, bool callback, std::uint64_t failed) {
    if (count && !callback)
        return std::unexpected(DispatchError{DispatchFailure::invalid_action,count});
    if (failed != count)
        return std::unexpected(DispatchError{DispatchFailure::callback_failed,failed});
    return count;
}
static bool good(const Result& current,std::uint64_t value) {
    return current.has_value() && *current==value;
}
static bool bad(const Result& current,DispatchFailure why,std::uint64_t index) {
    return !current && current.error().kind==why && current.error().index==index;
}
int main() {
    Result state;
    if(!good(state,0))return 1;
    for(unsigned i=0;i<16;++i) {
        Result done=finish(42+i,true,42+i);
        Result invalid=finish(42+i,false,42+i);
        Result failure=finish(42+i,true,i);
        if(!good(done,42+i))return 2;
        if(!bad(invalid,DispatchFailure::invalid_action,42+i))return 3;
        if(!bad(failure,DispatchFailure::callback_failed,i))return 4;
        state=done;
        if(!good(state,42+i))return 5;
        state=invalid;
        if(!bad(state,DispatchFailure::invalid_action,42+i))return 6;
        state=failure;
        if(!bad(state,DispatchFailure::callback_failed,i))return 7;
        Result copied=state;
        state=std::uint64_t(90+i);
        if(!good(state,90+i) || !bad(copied,DispatchFailure::callback_failed,i))return 8;
        state=state;
        if(!good(state,90+i))return 9;
        Unit unit;
        if(!unit)return 10;
        unit=std::unexpected(DispatchError{DispatchFailure::callback_failed,i});
        if(unit || unit.error().index!=i || unit.error().kind!=DispatchFailure::callback_failed)return 11;
        Unit copy=unit;
        unit=Unit{};
        if(!unit || copy || copy.error().index!=i)return 12;
        *unit;
        unit=copy;
        if(unit || unit.error().index!=i)return 13;
    }
    std::expected<DispatchError,unsigned> member=DispatchError{DispatchFailure::callback_failed,42};
    if(!member || member->kind!=DispatchFailure::callback_failed || member->index!=42)return 14;
    std::expected<unsigned,unsigned> same=1u;
    if(!same || *same!=1u)return 15;
    same=std::unexpected(2u);
    if(same || same.error()!=2u)return 16;
    return 42;
}
