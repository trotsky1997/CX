// SPDX-License-Identifier: Apache-2.0
#include <cx/native_unexpected.hpp>
#include "dispatch_error.hpp"
using Error=cxrt::DispatchError;
using Failure=cxrt::DispatchFailure;
const Error& escape() noexcept {
    Error input{Failure::callback_failed,18446744073709551557ul};
    const auto result=std::unexpected(input);
    return result.error();
}
int main(){return 42;}
