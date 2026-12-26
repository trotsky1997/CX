#include <cx/core/bounded_buffer.hpp>
using Block=cx::BoundedBufferBlock<4>;
struct Ledger {
    int allocated=0,released=0,rejected=0,rolled=0;
    int mode=0;
    Block* acquire() {
        if(mode==1){++rejected;return nullptr;}
        Block* p=new Block;++allocated;
        if(mode==2){delete p;++released;++rolled;throw 9;}
        return p;
    }
    void release(Block* p) noexcept{delete p;++released;}
};
int main(){
    using Buffer=cx::BoundedBuffer<4,Ledger>;
    Ledger a,b;
    int value=123;
    {
        Buffer first(a),second(b);
        if(first.size()!=0||first.capacity()!=4||first.read(0,value)||value!=123||first.write(0,99)||first.resize(5)||a.allocated!=0)return 1;
        a.mode=1;if(first.append(12)||!first.empty()||a.rejected!=1)return 2;
        a.mode=2;bool caught=false;
        try{(void)first.resize(2,17);}catch(int code){caught=code==9;}
        if(!caught||!first.empty()||a.rolled!=1||a.allocated!=1||a.released!=1)return 3;
        a.mode=0;if(!first.append(7)||!first.resize(4,11)||first.append(19)||first.resize(5)||!first.write(3,42))return 4;
        if(!first.read(0,value)||value!=7||!first.read(3,value)||value!=42||a.allocated!=2)return 5;
        if(!first.resize(1)||first.read(3,value)||value!=42||!first.resize(4,17)||!first.read(3,value)||value!=17)return 6;
        first.clear();if(!first.empty()||!first.append(42)||a.allocated!=2||!second.append(8))return 7;
        second=static_cast<Buffer&&>(first);
        if(!first.empty()||&second.resource()!=&a||b.released!=1||!second.read(0,value)||value!=42)return 8;
        if(!first.append(9)||a.allocated!=3)return 9;
        first.reset();first.reset();
        if(a.released!=2||second.size()!=1||!second.read(0,value)||value!=42)return 10;
    }
    if(a.allocated!=3||a.released!=3||a.rejected!=1||a.rolled!=1||b.allocated!=1||b.released!=1)return 11;
    return value;
}
