// SPDX-License-Identifier: Apache-2.0
#include <vector>
#include <set>
#include <string>
#include <utility>
using Members=std::set<std::string>;
static_assert(__is_constructible(Members));
static_assert(noexcept(Members(std::declval<Members&&>())));
static_assert(noexcept(std::declval<Members&>().~Members()));
static_assert(cx::rt::finite_vector_detail::supported<Members>::value);
int main(){
    std::vector<Members> members;
    const char bytes[]={'k',char(),static_cast<char>(0x80),'y'};
    const std::string key(bytes,sizeof(bytes));
    const std::string prefix(bytes,1);
    const std::string* root_key=nullptr;
    const char* root_bytes=nullptr;
    unsigned accepted=0,duplicates=0;
    unsigned growth=0;
    for(unsigned depth=0;depth<6;++depth){
        const auto before=members.capacity();
        members.push_back(std::set<std::string>{});
        if(members.capacity()!=before)++growth;
        if(members.size()!=depth+1||!members.back().empty())return 1;
        auto inserted=members.back().insert(key);
        if(!inserted.second||!members.back().insert(prefix).second)return 2;
        accepted+=2;
        if(members.back().insert(key).second||members.back().insert(prefix).second)return 3;
        duplicates+=2;
        if(members.back().size()!=2||inserted.first->size()!=sizeof(bytes))return 4;
        if(!depth){root_key=&*inserted.first;root_bytes=inserted.first->data();}
        const auto root=members[0].find(key);
        if(root==members[0].end()||&*root!=root_key||root->data()!=root_bytes)return 5;
        for(unsigned i=0;i<sizeof(bytes);++i)if((*root)[i]!=bytes[i])return 6;
    }
    if(accepted!=12||duplicates!=12||growth!=2)return 7;
    for(unsigned depth=6;depth>0;--depth){
        if(members.size()!=depth||members.back().size()!=2||
           members.back().find(key)==members.back().end())return 8;
        members.pop_back();
        if(depth>1){
            const auto root=members[0].find(key);
            if(root==members[0].end()||&*root!=root_key||root->data()!=root_bytes)return 9;
        }
    }
    if(!members.empty())return 10;
    // A later object is a fresh set even when vector capacity is retained.
    const auto capacity=members.capacity();
    members.push_back(std::set<std::string>{});
    if(members.capacity()!=capacity||!members.back().empty()||
       !members.back().insert(key).second||members.back().insert(key).second)return 11;
    members.pop_back();
    if(!members.empty())return 12;
    return 42;
}
