// SPDX-License-Identifier: Apache-2.0
#include <utility>
#include <type_traits>
#include "vendor-value-enum.excerpt.hpp"
using Tag=nlohmann::detail::value_t;
static_assert(__is_enum(Tag));
static_assert(sizeof(Tag)==1);
static_assert(std::is_same<decltype(std::swap(std::declval<Tag&>(),std::declval<Tag&>())),void>::value);
static_assert(noexcept(std::swap(std::declval<Tag&>(),std::declval<Tag&>())));
constexpr bool constexpr_exchange(){
    Tag a=Tag::null,b=Tag::discarded;
    std::swap(a,b);
    std::swap(a,a);
    return a==Tag::discarded&&b==Tag::null;
}
static_assert(constexpr_exchange());

// Same selected unqualified call shape and lvalue tag identities as
// basic_json::operator=; do not instantiate/imitate its payload union.
void exchange_tag(Tag& left,Tag& right) noexcept {
    using std::swap;
    swap(left,right);
}
int main(){
    const Tag all[]={Tag::null,Tag::object,Tag::array,Tag::string,Tag::boolean,
        Tag::number_integer,Tag::number_unsigned,Tag::number_float,Tag::binary,Tag::discarded};
    unsigned ordered=0,self=0;
    for(unsigned i=0;i<10;++i){
        for(unsigned j=0;j<10;++j){
            Tag first=all[i],second=all[j];
            exchange_tag(first,second);
            if(first!=all[j]||second!=all[i])return 1;
            std::swap(first,second);
            if(first!=all[i]||second!=all[j])return 2;
            ++ordered;
        }
        Tag value=all[i];
        exchange_tag(value,value);
        if(value!=all[i])return 3;
        ++self;
    }
    if(ordered!=100||self!=10)return 4;
    return 42;
}
