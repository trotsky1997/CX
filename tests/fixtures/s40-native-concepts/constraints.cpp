#include <concepts>
#include <span>
#include <array>
#include "integer_concept.hpp"
#include "result.hpp"

enum class Scoped : unsigned {};
struct Explicit {
    int value;
    explicit Explicit(int input) noexcept:value(input) {}
};
struct Deleted { Deleted()=delete; };
class Private { Private(int); };
struct TwoArgs {
    int value;
    TwoArgs(int a,int b) noexcept:value(a+b) {}
};
struct ThrowDtor { ~ThrowDtor() noexcept(false) {} };
struct DeletedDtor { ~DeletedDtor()=delete; };

static_assert(std::same_as<int,int>);
static_assert(!std::same_as<int,const int>);
static_assert(std::same_as<int&,int&>);
static_assert(!std::same_as<int&,int>);
static_assert(std::integral<bool>);
static_assert(std::integral<const volatile unsigned long long>);
static_assert(std::integral<char>);
static_assert(std::integral<wchar_t>);
static_assert(std::integral<char8_t>);
static_assert(std::integral<char16_t>);
static_assert(std::integral<char32_t>);
static_assert(!std::integral<int&>);
static_assert(!std::integral<double>);
static_assert(!std::integral<int*>);
static_assert(!std::integral<Scoped>);
static_assert(cx::integer<int>);
static_assert(cx::integer<const unsigned long>);
static_assert(cx::integer<signed char>);
static_assert(cx::integer<unsigned char>);
static_assert(!cx::integer<bool>);
static_assert(!cx::integer<char>);
static_assert(!cx::integer<wchar_t>);
static_assert(!cx::integer<char8_t>);
static_assert(!cx::integer<char16_t>);
static_assert(!cx::integer<char32_t>);
static_assert(!cx::integer<int&>);
static_assert(!cx::integer<Scoped>);
static_assert(std::destructible<int>);
static_assert(std::destructible<Explicit>);
static_assert(!std::destructible<ThrowDtor>);
static_assert(!std::destructible<DeletedDtor>);
static_assert(!std::destructible<void>);
static_assert(std::constructible_from<int>);
static_assert(std::constructible_from<Explicit,int>);
static_assert(!std::constructible_from<Explicit>);
static_assert(!std::constructible_from<Deleted>);
static_assert(!std::constructible_from<Private,int>);
static_assert(std::constructible_from<TwoArgs,int,int>);
static_assert(!std::constructible_from<TwoArgs,int>);
static_assert(!std::constructible_from<ThrowDtor>);
static_assert(std::constructible_from<cx::Error,cx::ErrorCode>);
static_assert(!std::constructible_from<cx::Error>);
static_assert(std::constructible_from<std::span<int,4>,std::array<int,4>&>);
static_assert(!std::constructible_from<std::span<const int,4>,std::array<int,4>&&>);
static_assert(!std::constructible_from<std::span<int,4>,const std::array<int,4>&>);

template<cx::integer T> int selected(T value) {return static_cast<int>(value);}
template<class T> requires (!cx::integer<T>) int selected(T) {return -1;}
template<std::integral T> int refined(T) {return 1;}
template<class T> requires (std::integral<T> && std::same_as<T,int>) int refined(T value) {return value;}
template<class T,class... Args> requires std::constructible_from<T,Args...>
T make(Args... args) {return T(args...);}
int main() {
    for(unsigned i=0;i<16;++i) {
        if(selected(static_cast<int>(i))!=static_cast<int>(i))return 1;
        if(selected(static_cast<unsigned long>(i))!=static_cast<int>(i))return 2;
        if(selected(static_cast<bool>(i))!=-1||selected(static_cast<char>(i))!=-1)return 3;
        if(refined(static_cast<int>(i))!=static_cast<int>(i))return 4;
        if(refined(static_cast<unsigned>(i))!=1)return 5;
    }
    auto one=make<Explicit>(42);
    auto two=make<TwoArgs>(19,23);
    if(one.value!=42||two.value!=42)return 6;
    return 42;
}
