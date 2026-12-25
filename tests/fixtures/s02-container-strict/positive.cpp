// SPDX-License-Identifier: Apache-2.0
#include <cx/core/static_vec.hpp>
#include <cx/core/ring.hpp>
#include <cx/core/bounded_matrix_view.hpp>
#include <array>
int main() {
    using Index=cx::Bounded<int,-2,4>;
    const auto index=Index::make(1);
    const auto negative=Index::make(-1);
    if(!index || !negative) return 1;
    cx::StaticVec<int,2> stack;
    if(!stack.try_emplace(4) || !stack.try_emplace(42)) return 2;
    {
        auto ref=stack.try_at(*index);
        if(!ref) return 3;
        if(ref->get()!=42) return 4;
    } // end the borrow before mutating the owning collection
    if(stack.try_at(*negative)) return 5;
    if(!stack.discard_back() || stack.size()!=1) return 6;
    if(stack.try_at(*index)) return 7;

    cx::Ring<int,2> fifo;
    if(!fifo.try_emplace(1) || !fifo.try_emplace(2)) return 8;
    if(!fifo.discard_front() || !fifo.try_emplace(3)) return 9;
    {
        auto ref=fifo.try_at(*index);
        if(!ref) return 10;
        if(ref->get()!=3) return 11;
    }
    // Mutation is legal after the prior successful checked loan has ended.
    if(!fifo.discard_front() || fifo.size()!=1) return 12;
    fifo.clear();
    if(!fifo.empty()) return 12;

    std::array<int,4> storage{1,2,3,4};
    auto view=cx::BoundedMatrixView<int>::make(storage,2,2,2,1);
    if(!view) return 13;
    if(view->at(*negative,0)) return 14;
    {
        auto scalar=view->at(*index,*index);
        if(!scalar) return 15;
        if(scalar->get()!=4) return 16;
    }
    auto inner=view->subview(0,0,1,2,2,1);
    if(!inner) return 17;
    const auto second=inner->at(0,*index);
    if(!second) return 18;
    return second->get()==2 ? 0 : 19;
}
