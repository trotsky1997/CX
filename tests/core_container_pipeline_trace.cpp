// SPDX-License-Identifier: Apache-2.0
#include <cx/core/buffer.hpp>
#include <cx/core/bounded_matrix_view.hpp>
#include <cx/core/ring.hpp>
#include <cx/core/static_vec.hpp>
#include <cassert>
#include <iostream>
using namespace cx;
int main() {
    auto storage=Buffer::with_size(16);
    for(std::size_t i=0;i<storage.size();++i) storage.try_at(i)->get()=std::byte(i);
    auto matrix=BoundedMatrixView<std::byte>::make(storage.bytes(),4,4,4,1);
    assert(matrix);auto stepped=matrix->subview(0,1,2,2,2,2);assert(stepped);
    assert(stepped->at(1,1)->get()==std::byte{11});
    stepped->at(1,1)->get()=std::byte{42};assert(storage.try_at(11)->get()==std::byte{42});
    struct Job {std::size_t offset,count;};
    Ring<Job,2> jobs;assert(jobs.try_emplace(Job{0,2}) && jobs.try_emplace(Job{9,3}));
    auto first=jobs.try_pop();assert(first && first->offset==0);
    assert(jobs.try_emplace(Job{15,1}));assert(jobs.size()==2);
    using Slot=Bounded<int,0,4>;
    const auto one=*Slot::make(1);
    StaticVec<Buffer,2> owned;
    for(int i:{0,1}){
        const auto job=jobs.try_at(i)->get();
        auto slice=storage.copy_slice(job.offset,job.count);assert(slice);
        assert(owned.try_push(std::move(*slice)));
    }
    assert(owned.try_at(0)->get().try_at(2)->get()==std::byte{42});
    auto copy=owned.try_at(one)->get().clone();
    assert(copy.try_at(0)->get()==std::byte{15});
    storage.clear();jobs.clear();owned.clear();
    assert(copy.size()==1 && copy.try_at(0)->get()==std::byte{15});
    assert(!storage.slice(9,1) && !jobs.try_at(-1) && !owned.try_at(one));
    std::cout<<"matrix_physical_write=11 value=42 ring_wrap=1 owned_ranges=2 retained_value=15 invalid_ranges=3\n";
}
