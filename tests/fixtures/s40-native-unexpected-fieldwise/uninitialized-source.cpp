// SPDX-License-Identifier: Apache-2.0
#include <cx/native_unexpected.hpp>
#include "dispatch_error.hpp"
using Error=cxrt::DispatchError;
using Failure=cxrt::DispatchFailure;
int main(){
    Error input;
    const auto result=std::unexpected(input);
    if(result.error().kind!=Failure::callback_failed)return 1;
    return 42;
}
