#include "dispatch_error.hpp"
#include "dispatch_limits.hpp"

// Actual source types, not mirror records. These ordinary compile-time
// ABI observations do not themselves imply a Strict lifetime proof.
static_assert(sizeof(cxrt::DispatchFailure)==1);
static_assert(alignof(cxrt::DispatchFailure)==1);
static_assert(sizeof(cxrt::DispatchError)==16);
static_assert(alignof(cxrt::DispatchError)==8);
static_assert(__builtin_offsetof(cxrt::DispatchError,kind)==0);
static_assert(__builtin_offsetof(cxrt::DispatchError,index)==8);
static_assert(sizeof(cxrt::Limits)==32);
static_assert(alignof(cxrt::Limits)==8);
static_assert(__builtin_offsetof(cxrt::Limits,processors)==0);
static_assert(__builtin_offsetof(cxrt::Limits,memory)==8);
static_assert(__builtin_offsetof(cxrt::Limits,quota)==16);
static_assert(__builtin_offsetof(cxrt::Limits,period)==24);
int main(){return 42;}
