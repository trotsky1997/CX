// SPDX-License-Identifier: Apache-2.0
#include "union-payload.excerpt.hpp"
static_assert(noexcept(std::swap(std::declval<Payload&>(),std::declval<Payload&>())));
static_assert(std::is_same<decltype(std::swap(std::declval<Payload&>(),std::declval<Payload&>())),void>::value);

// Same independent CP86 owner/tag checks; actual new selected API body
// is the only exchange operation now. Keep external tags correlated.
bool exercise(Payload& left,Kind& lt,Payload& right,Kind& rt) noexcept {
    if(lt==rt)return false;
    Kind old_left=lt;
    using std::swap;
    swap(left,right);
    lt=rt;rt=old_left;
    std::swap(left,left);
    std::swap(right,right);
    return true;
}
// Prior enum overload is affected by new overload resolution; one
// actual check, not the prior 200 exchange suite replay.
bool affected_enum_overload() noexcept {
    Kind a=Kind::ip,b=Kind::flag;
    std::swap(a,b);
    return a==Kind::flag&&b==Kind::ip;
}
#include "union-owner-controls.excerpt.hpp"
int main(){
    if(!affected_enum_overload())return 9;
    return owner_checks();
}
