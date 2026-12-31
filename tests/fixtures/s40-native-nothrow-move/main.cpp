// SPDX-License-Identifier: Apache-2.0
#include <type_traits>
#include <utility>
#include <string>
enum class Kind : unsigned char { old, fresh };
union Payload { int i; unsigned long u; };
struct EmptyBase {};
struct Counts { int moves; int assigns; int destroyed; };
struct Tracked {
    int value; Counts* counts;
    Tracked(int v,Counts* c) noexcept : value(v),counts(c) {}
    Tracked(Tracked&& other) noexcept : value(other.value),counts(other.counts) {++counts->moves;other.value=-1;}
    Tracked& operator=(Tracked&& other) noexcept {value=other.value;counts=other.counts;++counts->assigns;other.value=-1;return *this;}
    ~Tracked() noexcept {++counts->destroyed;}
};
struct ThrowMove {
    ThrowMove(ThrowMove&&) noexcept(false);
    ThrowMove& operator=(ThrowMove&&) noexcept(false);
};
struct CopyOnly {
    CopyOnly(const CopyOnly&) noexcept;
    CopyOnly& operator=(const CopyOnly&) noexcept;
};
struct Deleted {
    Deleted(Deleted&&)=delete;
    Deleted& operator=(Deleted&&)=delete;
};
struct ThrowDtor { ~ThrowDtor() noexcept(false); };
using Qualified=void() const;
static_assert(std::is_nothrow_move_constructible<Kind>::value);
static_assert(std::is_nothrow_move_assignable<Kind>::value);
static_assert(std::is_nothrow_move_constructible<Payload>::value);
static_assert(std::is_nothrow_move_assignable<Payload>::value);
static_assert(std::is_nothrow_move_assignable<EmptyBase>::value);
static_assert(std::is_nothrow_move_constructible<Tracked>::value);
static_assert(std::is_nothrow_move_assignable<Tracked>::value);
static_assert(!std::is_nothrow_move_constructible<ThrowMove>::value);
static_assert(!std::is_nothrow_move_assignable<ThrowMove>::value);
static_assert(std::is_nothrow_move_constructible<CopyOnly>::value);
static_assert(std::is_nothrow_move_assignable<CopyOnly>::value);
static_assert(!std::is_nothrow_move_constructible<Deleted>::value);
static_assert(!std::is_nothrow_move_assignable<Deleted>::value);
static_assert(!std::is_nothrow_move_constructible<ThrowDtor>::value);
static_assert(std::is_move_assignable<ThrowDtor>::value);
static_assert(std::is_nothrow_move_constructible<const int>::value);
static_assert(!std::is_nothrow_move_assignable<const int>::value);
static_assert(std::is_nothrow_move_constructible<int&>::value);
static_assert(std::is_nothrow_move_assignable<int&>::value);
static_assert(std::is_nothrow_move_constructible<int&&>::value);
static_assert(std::is_nothrow_move_assignable<int&&>::value);
static_assert(!std::is_nothrow_move_constructible<void>::value);
static_assert(!std::is_nothrow_move_assignable<void>::value);
static_assert(!std::is_nothrow_move_constructible<Qualified>::value);
static_assert(!std::is_nothrow_move_assignable<Qualified>::value);
static_assert(std::is_nothrow_move_constructible<std::string>::value);
static_assert(std::is_nothrow_move_assignable<std::string>::value);
// Same genuinely dependent five conditions as the required copy-assignment
// exception specification, without claiming the vendor body itself ran.
template<class E,class V,class B>
void transfer(E& e,E& other_e,V& v,V& other_v,B& b,B& other_b) noexcept(
    std::is_nothrow_move_constructible<E>::value&&
    std::is_nothrow_move_assignable<E>::value&&
    std::is_nothrow_move_constructible<V>::value&&
    std::is_nothrow_move_assignable<V>::value&&
    std::is_nothrow_move_assignable<B>::value) {
    E next_e(std::move(other_e));e=std::move(next_e);
    V next_v(std::move(other_v));v=std::move(next_v);
    b=std::move(other_b);
}
static_assert(noexcept(transfer(std::declval<Kind&>(),std::declval<Kind&>(),
    std::declval<Payload&>(),std::declval<Payload&>(),std::declval<EmptyBase&>(),std::declval<EmptyBase&>())));
static_assert(!noexcept(transfer(std::declval<Kind&>(),std::declval<Kind&>(),
    std::declval<ThrowMove&>(),std::declval<ThrowMove&>(),std::declval<EmptyBase&>(),std::declval<EmptyBase&>())));
static_assert(noexcept(transfer(std::declval<Kind&>(),std::declval<Kind&>(),
    std::declval<Tracked&>(),std::declval<Tracked&>(),std::declval<EmptyBase&>(),std::declval<EmptyBase&>())));
int main(){
    Kind a=Kind::old,s=Kind::fresh;EmptyBase b,c;
    Payload p{.i=1},q{.i=42};
    transfer(a,s,p,q,b,c);
    if(a!=Kind::fresh||p.i!=42||q.i!=42)return 1;
    Counts counts{0,0,0};
    {
        Tracked dst(3,&counts),src(42,&counts);
        transfer(a,s,dst,src,b,c);
        if(dst.value!=42||src.value!=-1||counts.moves!=1||counts.assigns!=1||counts.destroyed!=1)return 2;
    }
    if(counts.moves!=1||counts.assigns!=1||counts.destroyed!=3)return 3;
    std::string owned("real selected native string ownership move");
    auto original=owned.data();auto extent=owned.size();
    std::string moved(std::move(owned));
    if(moved.data()!=original||moved.size()!=extent||!owned.empty())return 4;
    std::string final("old");
    final=std::move(moved);
    if(final.data()!=original||final.size()!=extent||!moved.empty()||final[0]!='r')return 5;
    return 42;
}
