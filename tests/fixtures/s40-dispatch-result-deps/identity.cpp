#include "cxrt.hpp"
#include "../../../support/cx/core/result.hpp"
#include <type_traits>

// Historical alias is exactly the selected same standard type,
// not an equivalent-looking substitute or a different layout.
static_assert(std::is_same<cxrt::DispatchResult,
    cx::Result<std::uint64_t,cxrt::DispatchError>>::value);
static_assert(std::is_same<cxrt::DispatchResult,
    std::expected<std::uint64_t,cxrt::DispatchError>>::value);
static_assert(std::is_same<decltype(cxrt::DispatchError::index),std::uint64_t>::value);
static_assert(std::is_same<decltype(cxrt::DispatchError::kind),cxrt::DispatchFailure>::value);
extern "C" bool cxrt_dispatch_type_identity() noexcept {return true;}
