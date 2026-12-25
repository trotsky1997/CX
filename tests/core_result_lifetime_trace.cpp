// SPDX-License-Identifier: Apache-2.0
// No host linker substitution, no fake std, no unsafe negative execution.
// The expected active-alternative model is tracked through real constructors,
// moves, assignments and destructors of explicitly noncopyable value/error types.
#include <cx/core/result.hpp>
#include <utility>

struct Ledger {
    int live[2] = {0,0};
    int constructed[2] = {0,0};
    int destroyed[2] = {0,0};
    int moved[2] = {0,0};
};
template<int Tag> struct Token {
    Ledger& ledger;
    int id;
    Token()=delete;
    explicit Token(Ledger& state,int n) noexcept:ledger(state),id(n) {
        ++ledger.live[Tag];++ledger.constructed[Tag];
    }
    Token(const Token&)=delete;
    Token& operator=(const Token&)=delete;
    Token(Token&& other) noexcept:ledger(other.ledger),id(other.id) {
        ++ledger.live[Tag];++ledger.constructed[Tag];++ledger.moved[Tag];other.id=-1;
    }
    Token& operator=(Token&& other) noexcept {
        id=other.id;++ledger.moved[Tag];other.id=-1;return *this;
    }
    ~Token() noexcept {--ledger.live[Tag];++ledger.destroyed[Tag];}
};
using Value=Token<0>;
using Failure=Token<1>;
using Outcome=cx::Result<Value,Failure>;

int main(){
    Ledger ledger{};
    {
        Outcome item(Value(ledger,11));
        if(!item||item->id!=11||ledger.live[0]!=1||ledger.live[1]!=0)return 1;
        item=Outcome(cx::Unexpected(Failure(ledger,20)));
        if(item||item.error().id!=20||ledger.live[0]!=0||ledger.live[1]!=1)return 2;
        item=Outcome(Value(ledger,30));
        if(!item||item.value().id!=30||ledger.live[0]!=1||ledger.live[1]!=0)return 3;
        item=Outcome(Value(ledger,31));
        if(!item||item->id!=31||ledger.live[0]!=1||ledger.live[1]!=0)return 4;
        Outcome moved(std::move(item));
        if(!moved||moved->id!=31||!item||ledger.live[0]!=2||ledger.live[1]!=0)return 5;
        item=Outcome(cx::Unexpected(Failure(ledger,41)));
        if(item||item.error().id!=41||ledger.live[0]!=1||ledger.live[1]!=1)return 6;
        item=Outcome(cx::Unexpected(Failure(ledger,42)));
        if(item||item.error().id!=42||ledger.live[0]!=1||ledger.live[1]!=1)return 7;
        cx::Result<void,Failure> done;
        if(!done||ledger.live[1]!=1)return 8;
        done=cx::Result<void,Failure>(cx::Unexpected(Failure(ledger,50)));
        if(done||done.error().id!=50||ledger.live[1]!=2)return 9;
        done=cx::Result<void,Failure>();
        if(!done||ledger.live[1]!=1)return 10;
    }
    if(ledger.live[0]!=0||ledger.live[1]!=0)return 11;
    if(ledger.constructed[0]!=ledger.destroyed[0]||ledger.constructed[1]!=ledger.destroyed[1])return 12;
    if(ledger.constructed[0]<3||ledger.constructed[1]<3||ledger.moved[0]==0||ledger.moved[1]==0)return 13;
    cx::Result<int,int> same(42);
    cx::Result<int,int> other(cx::Unexpected(42));
    if(!same||*same!=42||other||other.error()!=42)return 14;
    same=std::move(other);
    if(same||same.error()!=42)return 15;
    return 0;
}
