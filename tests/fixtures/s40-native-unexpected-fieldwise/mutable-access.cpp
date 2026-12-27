// SPDX-License-Identifier: Apache-2.0
#include <cx/native_unexpected.hpp>
#include "dispatch_error.hpp"
using Error=cxrt::DispatchError;
using Failure=cxrt::DispatchFailure;
int main(){
    Error input{Failure::callback_failed,18446744073709551557ul};
    auto result=std::unexpected(input);
    result.error().index=42ul;
    return 42;
}
