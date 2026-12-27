// SPDX-License-Identifier: Apache-2.0
#include "../src/cli_stable_append.hpp"
struct Rejected { int value; };
int live=0,created=0,destroyed=0,failed=0;
struct Item {
    int value;
    const Item* prior;
    Item(int v,const Item* p):value(v),prior(p) {
        if(v<0){++failed;throw Rejected{v};}
        ++live;++created;
    }
    Item(const Item&)=delete;
    Item(Item&&)=delete;
    ~Item() noexcept { --live;++destroyed; }
};
int main() {
    {
        cx::cli::StableAppend<Item> items;
        if(items.size()!=0||items.begin()!=items.end()) return 1;
        Item* first=&items.emplace_back(0,nullptr);
        Item* tail=first;
        for(int i=1;i<32;++i)tail=&items.emplace_back(i,tail);
        if(items.size()!=32||live!=32||created!=32||destroyed||first->value!=0||tail->value!=31)return 2;
        try {items.emplace_back(-1,tail);return 3;}
        catch(const Rejected& e){if(e.value!=-1)return 4;}
        if(items.size()!=32||live!=32||created!=32||destroyed||failed!=1)return 5;
        const Item* old_tail=tail;
        tail=&items.emplace_back(32,tail);
        if(tail->prior!=old_tail||items.size()!=33||first->value!=0)return 6;
        int n=0;const Item* previous=nullptr;
        const auto& view=items;
        for(const auto& item:view){
            if(item.value!=n||item.prior!=previous||(n==0 && &item!=first))return 7;
            previous=&item;++n;
        }
        if(n!=33||previous!=tail)return 8;
        n=0;
        for(auto& item:items){if(item.value!=n++)return 9;}
        if(n!=33)return 10;
    }
    if(live||created!=33||destroyed!=33||failed!=1)return 11;
    return 42;
}
