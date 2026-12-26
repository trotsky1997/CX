#include <cx/core/resource.hpp>
struct Ledger {
    int allocated=0;
    int released=0;
    int rejected=0;
    int rolled=0;
    int* acquire(int v) {
        if(v==-1){++rejected;return nullptr;}
        int* p=new int(v);++allocated;
        if(v==-2){delete p;++released;++rolled;throw 9;}
        return p;
    }
    void release(int* p) noexcept {delete p;++released;}
};
int main() {
    Ledger a,b;
    {
        cx::ResourceOwner<int,Ledger> one(a),two(b);
        if(!one.replace(42)||!two.replace(17))return 1;
        int* original=one.get();
        if(one.replace(-1)||one.get()!=original||*original!=42)return 2;
        bool thrown=false;
        try{(void)one.replace(-2);}catch(int code){thrown=(code==9);}
        if(!thrown||one.get()!=original||*original!=42||a.rolled!=1)return 3;
        two=static_cast<cx::ResourceOwner<int,Ledger>&&>(one);
        if(!one.empty()||two.get()!=original||&two.resource()!=&a||b.released!=1)return 4;
        if(a.allocated!=2||a.released!=1||b.allocated!=1)return 5;
        // Destruction releases the exact transferred allocation.
    }
    if(a.allocated!=2||a.released!=2||b.allocated!=1||b.released!=1||a.rejected!=1||a.rolled!=1)return 6;
    cx::ScalarSlotResource x,y;
    {
        cx::ResourceOwner<int,cx::ScalarSlotResource> one(x),two(y);
        if(!one.replace(7)||!two.replace(11))return 7;
        int* original=one.get();
        if(one.replace(8)||*original!=7)return 8;
        two=static_cast<cx::ResourceOwner<int,cx::ScalarSlotResource>&&>(one);
        if(!one.empty()||y.occupied()||!x.occupied()||two.get()!=original)return 9;
        two.reset();
        if(x.occupied()||!two.replace(42)||two.get()!=original||*two.get()!=42)return 10;
    }
    if(x.occupied()||y.occupied())return 11;
    cx::HeapResource<int> heap;
    cx::ResourceOwner<int,cx::HeapResource<int>> final(heap);
    if(!final.replace(42))return 12;
    return *final.get();
}
