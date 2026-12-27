// SPDX-License-Identifier: Apache-2.0
#include <type_traits>
#include <string>
#include <cstddef>

struct Incomplete;
struct Record{int field;};
using PlainFunction=int(int);
using NoThrowFunction=int(int) noexcept;
using QualifiedFunction=int() const &;
using Array=int[3];
using UnknownArray=const char[];
using Matrix=const unsigned char[2][3];
using CPointer=const int*;
using std::is_same;
static_assert(is_same<typename std::decay<const volatile int&>::type,int>::value);
static_assert(is_same<std::decay_t<int&&>,int>::value);
static_assert(is_same<std::decay_t<const Record&>,Record>::value);
static_assert(is_same<std::decay_t<const Incomplete&>,Incomplete>::value);
static_assert(is_same<std::decay_t<const volatile void>,void>::value);
static_assert(is_same<std::decay_t<const CPointer&>,const int*>::value);
static_assert(is_same<std::decay_t<int* const volatile>,int*>::value);
static_assert(is_same<std::decay_t<const int*&>,const int*>::value);
static_assert(is_same<std::decay_t<Array>,int*>::value);
static_assert(is_same<std::decay_t<const Array&>,const int*>::value);
static_assert(is_same<std::decay_t<UnknownArray>,const char*>::value);
static_assert(is_same<std::decay_t<Matrix&>,const unsigned char(*)[3]>::value);
static_assert(is_same<std::decay_t<PlainFunction>,int(*)(int)>::value);
static_assert(is_same<std::decay_t<PlainFunction&>,int(*)(int)>::value);
static_assert(is_same<std::decay_t<NoThrowFunction>,int(*)(int) noexcept>::value);
static_assert(is_same<std::decay_t<NoThrowFunction&>,int(*)(int) noexcept>::value);
static_assert(is_same<std::decay_t<QualifiedFunction>,QualifiedFunction>::value);

// Distinct dependent conditional type shape from the actual JSON
// default-value selection: character array/pointer -> owning string,
// otherwise actual decay. No whole vendor or generic ownership proof.
template<class T> using Bare=std::remove_cv_t<std::remove_reference_t<T>>;
template<class T> struct CStr : std::bool_constant<
    (std::is_array<Bare<T>>::value&&std::is_same<std::remove_cv_t<typename std::remove_extent<Bare<T>>::type>,char>::value)||
    (std::is_pointer<Bare<T>>::value&&std::is_same<std::remove_cv_t<std::remove_pointer_t<Bare<T>>>,char>::value)> {};
template<class T> using DefaultType=typename std::conditional<CStr<T>::value,std::string,typename std::decay<T>::type>::type;
static_assert(is_same<DefaultType<const char(&)[4]>,std::string>::value);
static_assert(is_same<DefaultType<const char* const&>,std::string>::value);
static_assert(is_same<DefaultType<const int&>,int>::value);
static_assert(is_same<DefaultType<int(&)[3]>,int*>::value);
static_assert(is_same<DefaultType<NoThrowFunction&>,int(*)(int) noexcept>::value);
static_assert(is_same<DefaultType<const std::string&>,std::string>::value);

int plus_one(int n) noexcept {return n+1;}
int main(){
    int data[3]={7,11,13};
    std::decay_t<decltype((data))> pointer=data;
    if(pointer!=data||pointer[1]!=11)return 1;
    pointer[1]=17;
    if(data[1]!=17||data[2]!=13)return 2;
    const unsigned char matrix[2][3]={{1,2,3},{4,5,6}};
    std::decay_t<decltype((matrix))> row=matrix;
    if(row!=matrix||row[1][2]!=6)return 3;
    std::decay_t<decltype(plus_one)> function=plus_one;
    if(function(41)!=42)return 4;
    const char text[]="word";
    DefaultType<decltype((text))> owned(text);
    if(owned!="word"||owned.size()!=4)return 5;
    const int scalar=9;
    DefaultType<decltype((scalar))> value=scalar;
    value+=4;
    if(value!=13||scalar!=9)return 6;
    return 42;
}
