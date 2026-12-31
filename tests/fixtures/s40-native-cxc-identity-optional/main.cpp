// SPDX-License-Identifier: Apache-2.0
#include "native_cxc_identity.hpp"
#include <optional>
#include <type_traits>
#include <utility>
#include <string_view>
using Identity=cx::NativeCxcIdentity;
static_assert(sizeof(Identity)==sizeof(std::string));
static_assert(sizeof(Identity)==40&&alignof(Identity)==8);
static_assert(sizeof(std::optional<Identity>)==48&&alignof(std::optional<Identity>)==8);
static_assert(std::is_nothrow_move_constructible<Identity>::value);
static_assert(std::is_nothrow_move_assignable<Identity>::value);
static_assert(noexcept(Identity::target_triple()));
int main(){
    const char bytes[]={'0','.','1','.','0','-','v',char(),static_cast<char>(0x80),'x'};
    std::string version(bytes,sizeof(bytes));const auto* original=version.data();
    std::optional<Identity> selected(Identity{std::move(version)});
    if(!selected||!version.empty()||selected->version.data()!=original||
       selected->version.size()!=sizeof(bytes))return 1;
    std::optional<Identity> copied(selected);
    if(!copied||copied->version.data()==original||copied->version.size()!=sizeof(bytes))return 2;
    auto* independent=copied->version.data();
    copied->version[0]='X';
    if(selected->version[0]!='0')return 3;
    std::optional<Identity> assigned;
    assigned=selected;
    if(!assigned||assigned->version.data()==original||assigned->version.data()==independent)return 4;
    std::optional<Identity> moved(std::move(selected));
    if(!moved||moved->version.data()!=original||!selected||!selected->version.empty())return 5;
    assigned=std::move(moved);
    if(!assigned||assigned->version.data()!=original||!moved||!moved->version.empty())return 6;
    copied=assigned;
    if(copied->version.data()!=independent||copied->version.size()!=sizeof(bytes))return 7;
    for(std::size_t i=0;i<sizeof(bytes);++i)
        if(copied->version[i]!=bytes[i]||assigned->version[i]!=bytes[i])return 8;
    std::string triple;triple=Identity::target_triple();
    if(triple!="x86_64-linux"||std::string_view(Identity::target_triple())!="x86_64-linux")return 9;
    copied.reset();assigned=std::nullopt;selected.reset();moved.reset();
    if(copied||assigned||selected||moved)return 10;
    return 42;
}
