// SPDX-License-Identifier: Apache-2.0
#include <cx/native_unexpected.hpp>
#include "dispatch_error.hpp"
using Error=cxrt::DispatchError;
using Failure=cxrt::DispatchFailure;
int main(){
    Error input{Failure::callback_failed,18446744073709551557ul};
    const auto result=std::unexpected(input);
    const auto* bytes=reinterpret_cast<const unsigned char*>(&result.error());
    return bytes[1]==0?42:1;
}
