#include "dispatch_budget.hpp"
using U=std::uint64_t;
using namespace cxrt;
using namespace cxrt::detail;
constexpr U top=18446744073709551615ull;
constexpr U mem=896ull*1024ull*1024ull;
static U once(U value,unsigned& calls) noexcept {++calls;return value;}
static bool automatic(Limits limits,U expected) noexcept {
    return dispatch_automatic_budget(limits)==expected;
}
static bool serial(U count,std::int32_t requested,bool active,bool expected,U value) noexcept {
    U out=99;
    return dispatch_serial_budget(count,requested,active,out)==expected &&
        out==(expected?value:99);
}
int main() {
    unsigned calls=0;
    if(dispatch_min_u64(0,top)!=0 || dispatch_min_u64(top,0)!=0 ||
       dispatch_min_u64(top,top)!=top || dispatch_min_u64(5,5)!=5 ||
       dispatch_min_u64(3,9)!=3 || dispatch_min_u64(9,3)!=3 ||
       dispatch_floor_one(0)!=1 || dispatch_floor_one(1)!=1 ||
       dispatch_floor_one(4294967295u)!=4294967295ull || dispatch_floor_one(top)!=top)
        return 1;
    if(dispatch_min_u64(once(9,calls),once(3,calls))!=3 || calls!=2 ||
       dispatch_floor_one(once(0,calls))!=1 || calls!=3)
        return 2;
    if(!automatic({0,0,0,0},1) || !automatic({64,top,0,0},32) ||
       !automatic({64,mem-1,0,0},1) || !automatic({64,mem,0,0},1) ||
       !automatic({64,2*mem,0,0},2) || !automatic({64,3*mem-1,0,0},2) ||
       !automatic({31,top,0,0},31) || !automatic({1,top,0,0},1) ||
       !automatic({64,top,0,1},32) || !automatic({64,top,1,0},32) ||
       !automatic({64,top,1,1},1) || !automatic({64,top,2,1},2) ||
       !automatic({64,top,10,3},4) || !automatic({64,top,9,3},3) ||
       !automatic({64,top,top,1},32) || !automatic({64,top,top,top},1) ||
       !automatic({64,top,top,top-1},2) || !automatic({0,top,top,1},1) ||
       !automatic({10,2*mem,top,1},2) || !automatic({10,top,3,2},2) ||
       !automatic({3,top,64,1},3))
        return 3;
    if(!serial(0,0,false,true,0) || !serial(1,7,false,true,1) ||
       !serial(99,-1,true,true,1) || !serial(99,0,true,true,1) ||
       !serial(99,2,true,false,0) || !serial(99,0,false,false,0) ||
       !serial(99,-1,false,false,0) || !serial(99,7,false,false,0) ||
       !serial(0,-1,true,true,0) || !serial(1,0,true,true,1))
        return 4;
    return 42;
}
