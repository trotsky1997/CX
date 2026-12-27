// SPDX-License-Identifier: Apache-2.0
#include <type_traits>
#include <string>
#include <utility>
struct Incomplete;
using PlainFunction=int(int);
using NoThrowFunction=int(int) noexcept;
using QualifiedFunction=int() const &;
using Array=int[3];
using UnknownArray=const char[];
using Matrix=const unsigned char[2][3];
using std::is_same;
template<class T> using Pointer=typename std::add_pointer<T>::type;
static_assert(is_same<Pointer<int>,int*>::value);
static_assert(is_same<Pointer<const int&>,const int*>::value);
static_assert(is_same<Pointer<volatile int&&>,volatile int*>::value);
static_assert(is_same<Pointer<const volatile int>,const volatile int*>::value);
static_assert(is_same<Pointer<int*>,int**>::value);
static_assert(is_same<Pointer<int* const&>,int* const*>::value);
static_assert(is_same<Pointer<const int* const&>,const int* const*>::value);
static_assert(is_same<Pointer<void>,void*>::value);
static_assert(is_same<Pointer<const volatile void>,const volatile void*>::value);
static_assert(is_same<Pointer<Incomplete>,Incomplete*>::value);
static_assert(is_same<Pointer<const Incomplete&>,const Incomplete*>::value);
static_assert(is_same<Pointer<Array>,int(*)[3]>::value);
static_assert(is_same<Pointer<const Array&>,const int(*)[3]>::value);
static_assert(is_same<Pointer<UnknownArray>,const char(*)[]>::value);
static_assert(is_same<Pointer<Matrix&>,const unsigned char(*)[2][3]>::value);
static_assert(is_same<Pointer<PlainFunction>,int(*)(int)>::value);
static_assert(is_same<Pointer<PlainFunction&>,int(*)(int)>::value);
static_assert(is_same<Pointer<NoThrowFunction>,int(*)(int) noexcept>::value);
static_assert(is_same<Pointer<QualifiedFunction>,QualifiedFunction>::value);
static_assert(is_same<Pointer<const std::string&>,const std::string*>::value);
static_assert(is_same<Pointer<std::string&>,std::string*>::value);

// Exact dependent reference-to-pointer spelling needed by the actual
// get_ref_impl call. Independent live owner test, not a JSON mock.
template<class Ref,class Owner>
typename std::add_pointer<Ref>::type owner_pointer(Owner& owner) noexcept {return &owner;}
template<class Ref,class Owner>
Ref owner_reference(Owner& owner) noexcept {
    auto* ptr=owner_pointer<Ref>(owner);
    return *ptr;
}
static_assert(is_same<decltype(owner_pointer<const std::string&>(std::declval<const std::string&>())),const std::string*>::value);
static_assert(is_same<decltype(owner_reference<std::string&>(std::declval<std::string&>())),std::string&>::value);
int main(){
    const char raw[]={'p','a','t','h',char(),static_cast<char>(0x80)};
    const std::string text(raw,sizeof(raw));
    const auto* data=text.data();const auto cap=text.capacity();
    const auto* ptr=owner_pointer<const std::string&>(text);
    const auto& ref=owner_reference<const std::string&>(text);
    if(ptr!=&text||&ref!=&text||ptr->data()!=data||ref.size()!=sizeof(raw)||ref.capacity()!=cap)return 1;
    for(unsigned i=0;i<sizeof(raw);++i)if(ref[i]!=raw[i])return 2;
    std::string mutable_text("abc");const char* mutable_data=mutable_text.data();
    auto* mutable_ptr=owner_pointer<std::string&>(mutable_text);
    auto& mutable_ref=owner_reference<std::string&>(mutable_text);
    if(mutable_ptr!=&mutable_text||&mutable_ref!=&mutable_text)return 3;
    mutable_ref[1]='x';
    if((*mutable_ptr)[1]!='x'||mutable_text!="axc"||mutable_text.data()!=mutable_data)return 4;
    int n=17;
    auto* scalar_ptr=owner_pointer<int&>(n);auto& scalar_ref=owner_reference<int&>(n);
    if(scalar_ptr!=&n||&scalar_ref!=&n)return 5;
    scalar_ref=42;
    if(*scalar_ptr!=42||n!=42)return 6;
    return 42;
}
