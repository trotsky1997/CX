#include "dispatch_error.hpp"
#include "dispatch_limits.hpp"

int main() {
    cxrt::DispatchError first{cxrt::DispatchFailure::invalid_action,18446744073709551615ul};
    cxrt::DispatchError second{cxrt::DispatchFailure::callback_failed,0ul};
    cxrt::Limits a{0ul,1ul,18446744073709551615ul,4294967296ul};
    cxrt::Limits b{18446744073709551615ul,4294967296ul,896ul,64ul};
    if(first.kind!=cxrt::DispatchFailure::invalid_action)return 1;
    if(first.index!=18446744073709551615ul)return 2;
    if(second.kind!=cxrt::DispatchFailure::callback_failed)return 3;
    if(second.index!=0ul)return 4;
    if(a.processors!=0ul)return 5;
    if(a.memory!=1ul)return 6;
    if(a.quota!=18446744073709551615ul)return 7;
    if(a.period!=4294967296ul)return 8;
    if(b.processors!=18446744073709551615ul)return 9;
    if(b.memory!=4294967296ul)return 10;
    if(b.quota!=896ul)return 11;
    if(b.period!=64ul)return 12;
    first.kind=cxrt::DispatchFailure::callback_failed;
    first.index=4294967297ul;
    second.kind=cxrt::DispatchFailure::invalid_action;
    second.index=18446744073709551614ul;
    a.processors=32ul;
    a.memory=8589934592ul;
    a.quota=0ul;
    a.period=18446744073709551615ul;
    b.processors=1ul;
    b.memory=18446744073709551614ul;
    b.quota=4294967297ul;
    b.period=1ul;
    if(first.kind!=cxrt::DispatchFailure::callback_failed)return 13;
    if(first.index!=4294967297ul)return 14;
    if(second.kind!=cxrt::DispatchFailure::invalid_action)return 15;
    if(second.index!=18446744073709551614ul)return 16;
    if(a.processors!=32ul)return 17;
    if(a.memory!=8589934592ul)return 18;
    if(a.quota!=0ul)return 19;
    if(a.period!=18446744073709551615ul)return 20;
    if(b.processors!=1ul)return 21;
    if(b.memory!=18446744073709551614ul)return 22;
    if(b.quota!=4294967297ul)return 23;
    if(b.period!=1ul)return 24;
    return 42;
}
