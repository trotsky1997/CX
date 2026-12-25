// SPDX-License-Identifier: Apache-2.0
#include <cx/core/result.hpp>
struct Value {
    int n;
    constexpr explicit Value(int v):n(v){}
    constexpr Value(Value&&) noexcept = default;
    constexpr Value& operator=(Value&&) noexcept = default;
    Value* operator&() noexcept { return nullptr; }
    const Value* operator&() const noexcept { return nullptr; }
};
int main() {
    cx::Result<Value,Value> first=Value(42);
    if(!first||first->n!=42)return 1;
    cx::Result<Value,Value> moved=std::move(first);
    if(!moved||moved->n!=42)return 2;
    moved=cx::Unexpected(Value(7));
    if(moved||moved.error().n!=7)return 3;
    moved=Value(13);
    return moved&&moved->n==13?0:4;
}
