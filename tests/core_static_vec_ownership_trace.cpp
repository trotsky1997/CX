// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <cassert>
#include <cstdio>
#include <type_traits>
#if defined(CX_TEST_IMPORT_CORE)
import cx.core;
#else
#include <cx/core.hpp>
#endif
struct Trace {
    std::array<int,4> order{};
    std::size_t destroyed=0;
    int live=0,constructed=0;
};
struct Owner {
    Trace& trace; const int id;
    Owner(Trace& t,int i) noexcept:trace(t),id(i){++t.constructed;++t.live;}
    Owner(const Owner&)=delete;Owner(Owner&&)=delete;
    ~Owner() noexcept {trace.order[trace.destroyed++]=id;--trace.live;}
};
template<class T>concept can_pop=requires(T& x){x.try_pop();};
using Stack=cx::StaticVec<Owner,3>;
static_assert(!can_pop<Stack>);
static_assert(noexcept(std::declval<Stack&>().discard_back()));
int main() {
    Trace state;
    {
        Stack stack;
        assert(stack.try_emplace(state,1)&&stack.try_emplace(state,2)&&stack.try_emplace(state,3));
        assert(state.live==3&&state.constructed==3);
        auto first=stack.try_at(0);auto address=&first->get();
        assert(!stack.try_emplace(state,9)&&state.constructed==3);
        assert(stack.discard_back()&&state.live==2&&state.destroyed==1&&state.order[0]==3);
        assert(&stack.try_at(0)->get()==address);
        assert(stack.try_emplace(state,4)&&state.live==3&&stack.try_at(2)->get().id==4);
        assert(stack.discard_back()&&state.order[1]==4);
        stack.clear();
        assert(state.live==0&&state.order[2]==2&&state.order[3]==1);
        auto empty=stack.discard_back();
        assert(!empty&&empty.error()==cx::StaticVecError::empty&&state.destroyed==4);
    }
    assert(state.destroyed==4&&state.constructed==4&&state.live==0);
    std::printf("static vec: destroyed=3,4,2,1 live=0 preserved-prefix=1 full-constructions=0\n");
}
