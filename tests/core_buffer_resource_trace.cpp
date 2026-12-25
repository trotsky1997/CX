// SPDX-License-Identifier: Apache-2.0
#include <cx/core/buffer.hpp>
#include <cassert>
#include <iostream>
#include <memory_resource>
#include <new>
class Ledger final : public std::pmr::memory_resource {
public:
    unsigned allocations=0,deallocations=0,rejected=0;
    std::size_t live=0, peak=0;
    bool closed_for_allocation=false;
private:
    void* do_allocate(std::size_t n,std::size_t a) override {
        if(closed_for_allocation) {++rejected;throw std::bad_alloc{};}
        void* p=std::pmr::new_delete_resource()->allocate(n,a);++allocations;live+=n;if(live>peak)peak=live;return p;
    }
    void do_deallocate(void* p,std::size_t n,std::size_t a) override {
        assert(live>=n);live-=n;++deallocations;std::pmr::new_delete_resource()->deallocate(p,n,a);
    }
    bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {return this==&other;}
};
int main() {
    using cx::Buffer;
    Ledger origin,destination;
    {
        auto first=Buffer::with_size(64,origin);first.bytes()[0]=std::byte{42};
        auto slice=first.copy_slice(0,1);assert(slice && &slice->resource()==&origin);
        auto independent=first.clone(destination);assert(independent.bytes()[0]==std::byte{42});
        auto* before=first.bytes().data();
        origin.closed_for_allocation=true;destination.closed_for_allocation=true;
        const auto alloc_before=origin.allocations+destination.allocations;
        auto invalid=first.copy_slice(65,1);assert(!invalid && origin.rejected==0);
        independent=std::move(first);
        assert(first.empty() && &independent.resource()==&origin && independent.bytes().data()==before);
        assert(destination.live==0 && origin.allocations+destination.allocations==alloc_before);
        bool failed=false;try {(void)independent.clone();} catch(const std::bad_alloc&){failed=true;}
        assert(failed && origin.rejected==1 && independent.bytes()[0]==std::byte{42});
        destination.closed_for_allocation=false;
        auto cross=independent.clone(destination);
        cross.bytes()[0]=std::byte{0};
        assert(independent.bytes()[0]==std::byte{42} && cross.bytes()[0]==std::byte{0});
    }
    assert(origin.live==0 && destination.live==0);
    assert(origin.allocations==origin.deallocations && destination.allocations==destination.deallocations);
    std::cout<<"origin_alloc="<<origin.allocations<<" target_alloc="<<destination.allocations
             <<" rejected="<<origin.rejected<<" live_after_destroy="<<origin.live+destination.live<<'\n';
}
