// SPDX-License-Identifier: Apache-2.0
// Independent language operation witness, not a JSON class or model.
#include <utility>
#include <type_traits>
#include <cstdint>
enum class Kind:std::uint8_t { ip,up,dp,cp,flag,signed_number,unsigned_number,real_number };
union Payload {
    int* ip;
    unsigned long* up;
    double* dp;
    char* cp;
    bool flag;
    std::int64_t signed_number;
    std::uint64_t unsigned_number;
    double real_number;
    Payload()=default;
    explicit Payload(int* p) noexcept:ip(p){}
    explicit Payload(unsigned long* p) noexcept:up(p){}
    explicit Payload(double* p) noexcept:dp(p){}
    explicit Payload(char* p) noexcept:cp(p){}
    explicit Payload(bool v) noexcept:flag(v){}
    explicit Payload(std::int64_t v) noexcept:signed_number(v){}
    explicit Payload(std::uint64_t v) noexcept:unsigned_number(v){}
    explicit Payload(double v) noexcept:real_number(v){}
    // No user copy/move, assignment or destructor. The compiler must
    // implement actual implicitly defined union operations.
};
static_assert(__is_union(Payload));
static_assert(sizeof(Payload)==8&&alignof(Payload)==8);
static_assert(__is_trivially_copyable(Payload));
static_assert(__is_trivially_constructible(Payload,Payload&&));
static_assert(__is_trivially_assignable(Payload&,Payload&&));
static_assert(__is_trivially_destructible(Payload));
static_assert(std::is_nothrow_move_constructible<Payload>::value);
static_assert(std::is_nothrow_move_assignable<Payload>::value);
bool same_active(const Payload& a,const Payload& b,Kind active) noexcept {
    switch(active){
    case Kind::ip:return a.ip==b.ip;
    case Kind::up:return a.up==b.up;
    case Kind::dp:return a.dp==b.dp;
    case Kind::cp:return a.cp==b.cp;
    case Kind::flag:return a.flag==b.flag;
    case Kind::signed_number:return a.signed_number==b.signed_number;
    case Kind::unsigned_number:return a.unsigned_number==b.unsigned_number;
    case Kind::real_number:return a.real_number==b.real_number;
    }
    return false;
}
bool exercise(Payload& left,Kind& lt,Payload& right,Kind& rt) noexcept {
    // Each tag describes only the currently active alternative. Real
    // implicit union move construction creates a new payload lifetime.
    Payload saved_left(std::move(left));
    Payload saved_right(std::move(right));
    if(!same_active(left,saved_left,lt)||!same_active(right,saved_right,rt))return false;
    Kind old_left=lt;
    // Genuine implicit move assignment, no representation access.
    left=std::move(saved_right);lt=rt;
    right=std::move(saved_left);rt=old_left;
    if(!same_active(left,saved_right,lt)||!same_active(right,saved_left,rt))return false;
    // Existing lifetime remains active under same-object move.
    left=std::move(left);
    right=std::move(right);
    return same_active(left,saved_right,lt)&&same_active(right,saved_left,rt);
}
int main(){
    // Four independently live local owners. Pointer alternatives are
    // non-owning; moving the union never actually destroys an owner.
    int i=17;unsigned long u=992ul;double d=3.25;char ch='x';
    Payload a(&i),b(true),c(&u),e(std::int64_t(-9223372036854775807l)),
        f(&d),g(std::uint64_t(18446744073709551557ul)),h(&ch),j(9.5);
    Kind at=Kind::ip,bt=Kind::flag,ct=Kind::up,et=Kind::signed_number,
        ft=Kind::dp,gt=Kind::unsigned_number,ht=Kind::cp,jt=Kind::real_number;
    if(!exercise(a,at,b,bt)||!exercise(c,ct,e,et)||
       !exercise(f,ft,g,gt)||!exercise(h,ht,j,jt))return 1;
    if(at!=Kind::flag||bt!=Kind::ip||ct!=Kind::signed_number||et!=Kind::up||
       ft!=Kind::unsigned_number||gt!=Kind::dp||ht!=Kind::real_number||jt!=Kind::cp)return 2;
    if(!a.flag||b.ip!=&i||c.signed_number!=-9223372036854775807l||e.up!=&u||
       f.unsigned_number!=18446744073709551557ul||g.dp!=&d||h.real_number!=9.5||j.cp!=&ch)return 3;
    if(*b.ip!=17||*e.up!=992ul||*g.dp!=3.25||*j.cp!='x')return 4;
    if(!exercise(a,at,b,bt)||!exercise(c,ct,e,et)||
       !exercise(f,ft,g,gt)||!exercise(h,ht,j,jt))return 5;
    if(at!=Kind::ip||bt!=Kind::flag||ct!=Kind::up||et!=Kind::signed_number||
       ft!=Kind::dp||gt!=Kind::unsigned_number||ht!=Kind::cp||jt!=Kind::real_number)return 6;
    if(a.ip!=&i||!b.flag||c.up!=&u||e.signed_number!=-9223372036854775807l||
       f.dp!=&d||g.unsigned_number!=18446744073709551557ul||h.cp!=&ch||j.real_number!=9.5)return 7;
    if(*a.ip!=17||*c.up!=992ul||*f.dp!=3.25||*h.cp!='x')return 8;
    return 42;
}
