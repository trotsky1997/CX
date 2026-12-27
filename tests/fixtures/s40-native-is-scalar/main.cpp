// SPDX-License-Identifier: Apache-2.0
#include "selection.hpp"
enum PlainEnum{plain=1};
enum class Code:int{answer=42};
struct Record{int member;int method()const noexcept;};
struct Incomplete;
union Union{int x;float f;};
using Function=int(int);
using QualifiedFunction=int() const &;
using MemberObject=int Record::*;
using MemberFunction=int (Record::*)() const noexcept;
using std::is_scalar;
using std::is_scalar_v;
static_assert(is_scalar<bool>::value);
static_assert(is_scalar<const volatile int>::value);
static_assert(is_scalar<char>::value);
static_assert(is_scalar<unsigned long long>::value);
static_assert(is_scalar<double>::value);
static_assert(is_scalar<long double>::value);
static_assert(is_scalar<PlainEnum>::value);
static_assert(is_scalar<Code>::value);
static_assert(is_scalar<void*>::value);
static_assert(is_scalar<const int* const>::value);
static_assert(is_scalar<int(*)(int)>::value);
static_assert(is_scalar<MemberObject>::value);
static_assert(is_scalar<MemberFunction>::value);
static_assert(is_scalar<decltype(nullptr)>::value);
static_assert(is_scalar_v<const volatile Code>);
static_assert(is_scalar_v<MemberFunction>);
static_assert(!is_scalar<int&>::value);
static_assert(!is_scalar<int&&>::value);
static_assert(!is_scalar<int[3]>::value);
static_assert(!is_scalar<int[]>::value);
static_assert(!is_scalar<Function>::value);
static_assert(!is_scalar<QualifiedFunction>::value);
static_assert(!is_scalar<Record>::value);
static_assert(!is_scalar<Incomplete>::value);
static_assert(!is_scalar<Union>::value);
static_assert(!is_scalar<void>::value);
static_assert(!is_scalar_v<const Record&>);
static_assert(!is_scalar_v<int[2]>);

int main(){
    const Number answer{42};
    if(!(answer==42)||!(answer==Code::answer)||answer==41)return 1;
    const Number one{1};
    if(!(one==true)||!(one==plain)||one==false)return 2;
    int value=7;
    if(query(value)!=42||query(Code::answer)!=42||query(&value)!=42||query(nullptr)!=42)return 3;
    if(value!=7)return 4;
    return 42;
}
