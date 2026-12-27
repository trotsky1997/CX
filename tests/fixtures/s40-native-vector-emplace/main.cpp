// SPDX-License-Identifier: Apache-2.0
#include <vector>
#include <string>
#include <utility>
#include <type_traits>
unsigned made=0,moved=0,destroyed=0,live=0;
struct Token {
    int value;
    explicit Token(int n) noexcept:value(n){++made;++live;}
    Token(const Token&)=delete;
    Token& operator=(const Token&)=delete;
    Token(Token&& other) noexcept:value(other.value){other.value=-1;++moved;++live;}
    ~Token() noexcept {++destroyed;--live;}
};
using Tokens=std::vector<Token>;
static_assert(std::is_same<decltype(std::declval<Tokens&>().emplace_back(std::declval<Token&&>())),Token&>::value);
static_assert(std::is_same<decltype(std::declval<std::vector<std::string>&>().emplace_back(std::declval<std::string&&>())),std::string&>::value);
static_assert(sizeof(Token)==4&&sizeof(std::string)==40);
int main(){
    {
        Tokens owner;owner.reserve(2);
        Token a(11),b(13);
        const auto* reserved=owner.data();const auto cap=owner.capacity();
        if(cap!=2||live!=2)return 1;
        Token& r0=owner.emplace_back(std::move(a));
        if(&r0!=&owner.back()||r0.value!=11||a.value!=-1||moved!=1||
           owner.data()!=reserved||owner.capacity()!=cap||owner.size()!=1)return 2;
        Token& r1=owner.emplace_back(std::move(b));
        if(&r1!=&owner[1]||r1.value!=13||b.value!=-1||moved!=2||
           owner.data()!=reserved||owner.capacity()!=cap||owner.size()!=2)return 3;
        // Alias the actual existing element during growth; no stale
        // references to prior vector storage are read after this call.
        Token& last=owner.emplace_back(std::move(owner[0]));
        if(&last!=&owner.back()||last.value!=11||owner[0].value!=-1||
           owner[1].value!=13||owner.size()!=3||owner.capacity()!=4||
           moved!=5||destroyed!=2||live!=5)return 4;
    }
    if(made!=2||moved!=5||destroyed!=7||live!=0)return 5;
    std::vector<std::string> strings;strings.reserve(1);
    const char bytes[]={'a','b',char(),static_cast<char>(0x80),'z'};
    std::string payload(bytes,sizeof(bytes));
    const char* first_owner=payload.data();const auto* prior_vector=strings.data();
    auto& first=strings.emplace_back(std::move(payload));
    if(&first!=&strings.back()||first.data()!=first_owner||!payload.empty()||
       strings.data()!=prior_vector||strings.capacity()!=1||strings.size()!=1)return 6;
    auto& alias=strings.emplace_back(std::move(strings[0]));
    if(&alias!=&strings[1]||alias.data()!=first_owner||!strings[0].empty()||
       strings.capacity()!=2||strings.size()!=2||alias.size()!=sizeof(bytes))return 7;
    for(unsigned i=0;i<sizeof(bytes);++i)if(alias[i]!=bytes[i])return 8;
    std::string other("second");
    const char* second_owner=other.data();
    auto& external=strings.emplace_back(std::move(other));
    if(&external!=&strings.back()||external.data()!=second_owner||!other.empty()||
       strings[1].data()!=first_owner||strings.capacity()!=4||strings.size()!=3)return 9;
    const auto* stable=strings.data();
    auto& in_place=strings.emplace_back(std::move(strings[2]));
    if(&in_place!=&strings.back()||in_place.data()!=second_owner||!strings[2].empty()||
       strings[1].data()!=first_owner||strings.data()!=stable||strings.capacity()!=4||strings.size()!=4||
       in_place!="second")return 10;
    for(unsigned i=0;i<sizeof(bytes);++i)if(strings[1][i]!=bytes[i])return 11;
    return 42;
}
