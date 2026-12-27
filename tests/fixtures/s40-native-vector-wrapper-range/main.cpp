// SPDX-License-Identifier: Apache-2.0
#include "model.hpp"
#include <type_traits>
static_assert(__is_constructible(Value,const Wrapper&));
static_assert(!__is_constructible(Wrapper,const Wrapper&));
static_assert(noexcept(Value(std::declval<Value&&>())));
int main(){
    {
        const char bytes[]={'a',char(),static_cast<char>(0x80),'z'};
        Value borrowed(bytes,sizeof(bytes));
        const char* borrowing=borrowed.text.data();
        const Wrapper wrappers[]={Wrapper("owned-one",9),Wrapper(borrowed),Wrapper("owned-two",9)};
        const auto* first=wrappers[0].owned.text.data();
        const auto* last=wrappers[2].owned.text.data();
        if(live!=4)return 1;
        {
            std::vector<Value> values(wrappers,wrappers+3);
            if(values.size()!=3||values.capacity()!=3||live!=7||attempts!=3||completed!=3||
                owned_transfers!=2||borrowed_copies!=1||released!=0)return 2;
            if(values[0].text.data()!=first||values[2].text.data()!=last||
                values[0].text!="owned-one"||values[2].text!="owned-two"||
                !wrappers[0].owned.text.empty()||!wrappers[2].owned.text.empty())return 3;
            if(values[1].text.data()==borrowing||borrowed.text.data()!=borrowing||
                values[1].text.size()!=sizeof(bytes)||borrowed.text.size()!=sizeof(bytes))return 4;
            for(unsigned i=0;i<sizeof(bytes);++i)
                if(values[1].text[i]!=bytes[i]||borrowed.text[i]!=bytes[i])return 5;
        }
        if(live!=4||released!=3)return 6;
        const Wrapper* empty=nullptr;
        std::vector<Value> nothing(empty,empty);
        if(!nothing.empty()||nothing.capacity()!=0||nothing.data()!=nullptr||attempts!=3)return 7;
    }
    if(live!=0)return 8;
    {
        const Wrapper wrappers[]={Wrapper("first",5),Wrapper("second",6,true),Wrapper("third",5)};
        const char* second=wrappers[1].owned.text.data();
        const char* third=wrappers[2].owned.text.data();
        bool caught=false;
        try {std::vector<Value> values(wrappers,wrappers+3);return 9;}
        catch(const std::length_error&){caught=true;}
        if(!caught||live!=3||attempts!=5||completed!=4||released!=4||
           owned_transfers!=3||borrowed_copies!=1)return 10;
        // Successful source transfer is NOT undone by destination failure.
        if(!wrappers[0].owned.text.empty()||wrappers[1].owned.text.data()!=second||
           wrappers[1].owned.text!="second"||wrappers[2].owned.text.data()!=third||
           wrappers[2].owned.text!="third")return 11;
    }
    if(live!=0||released!=4)return 12;
    // One affected constructor's original same-element route.
    const int scalars[]={2,3};
    std::vector<int> exact(scalars,scalars+2);
    if(exact.size()!=2||exact[0]!=2||exact[1]!=3)return 13;
    return 42;
}
