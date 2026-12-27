// SPDX-License-Identifier: Apache-2.0
#include <type_traits>
#include <cstdint>
#include <cstring>

enum class ByteKind : unsigned char { first };
struct Plain {int value;};
union PlainUnion {int value;unsigned count;};
struct ExplicitDefault {int value;ExplicitDefault()=default;};
struct NontrivialDefault {int value;NontrivialDefault(){}};
struct MemberInit {int value=3;};
struct NontrivialDestructor {int value;~NontrivialDestructor(){}};
struct NoDefault {int value;explicit NoDefault(int v):value(v){}};
using Function=int(int);

using std::is_trivial;
static_assert(is_trivial<char>::value);
static_assert(is_trivial<signed char>::value);
static_assert(is_trivial<unsigned char>::value);
static_assert(is_trivial<const volatile unsigned char>::value);
static_assert(is_trivial<std::uint8_t>::value);
static_assert(is_trivial<int>::value);
static_assert(is_trivial<double>::value);
static_assert(is_trivial<ByteKind>::value);
static_assert(is_trivial<int*>::value);
static_assert(is_trivial<int[4]>::value);
static_assert(is_trivial<const unsigned char[]>::value);
static_assert(is_trivial<Plain>::value);
static_assert(is_trivial<PlainUnion>::value);
static_assert(is_trivial<ExplicitDefault>::value);
static_assert(is_trivial<Plain[2]>::value);
static_assert(!is_trivial<int&>::value);
static_assert(!is_trivial<void>::value);
static_assert(!is_trivial<Function>::value);
static_assert(!is_trivial<NontrivialDefault>::value);
static_assert(!is_trivial<MemberInit>::value);
static_assert(!is_trivial<NontrivialDestructor>::value);
static_assert(!is_trivial<NoDefault>::value);
static_assert(std::is_trivially_copyable<NontrivialDefault>::value);
static_assert(std::is_trivially_copyable<MemberInit>::value);
static_assert(std::is_trivially_copyable<NoDefault>::value);

// Distinct actual one-byte branch with the required size/triviality
// checks. These are live scalar character objects, no class padding.
template<class T> T copy_octet(std::uint8_t x) {
    static_assert(sizeof(T)==sizeof(std::uint8_t));
    static_assert(std::is_trivial<T>::value);
    T result;
    std::memcpy(&result,&x,sizeof(x));
    return result;
}
template<class T> bool roundtrip(std::uint8_t x) {
    T value=copy_octet<T>(x);
    std::uint8_t actual=0;
    std::memcpy(&actual,&value,sizeof(actual));
    return actual==x;
}
int main(){
    unsigned verified=0;
    for(unsigned n=0;n<256;++n){
        auto x=static_cast<std::uint8_t>(n);
        if(!roundtrip<char>(x))return 1;
        ++verified;
        if(!roundtrip<signed char>(x))return 2;
        ++verified;
        if(!roundtrip<unsigned char>(x))return 3;
        ++verified;
    }
    if(verified!=768u)return 4;
    return 42;
}
