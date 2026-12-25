// SPDX-License-Identifier: Apache-2.0
#include <cx/core/result.hpp>
constexpr bool model() {
    cx::Result<int> value=42;
    if(!value||*value!=42)return false;
    cx::Result<int> failure=cx::Unexpected(cx::Error::overflow());
    if(failure||failure.error().kind()!=cx::ErrorCode::overflow)return false;
    value=failure;
    if(value||value.error().kind()!=cx::ErrorCode::overflow)return false;
    value=7;
    return value && *value==7;
}
static_assert(model());
int main(){return model()?0:1;}
