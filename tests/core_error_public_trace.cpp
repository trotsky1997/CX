// SPDX-License-Identifier: Apache-2.0
#include <cx/core/error_report.hpp>
#include <cx/core/buffer.hpp>
#include <cassert>
#include <cstdlib>
#include <new>
#include <iostream>
namespace {
class Probe final : public std::pmr::memory_resource {
public:
    bool reject=false;
    unsigned attempted=0;
private:
    void* do_allocate(std::size_t size,std::size_t align) override {
        if(reject) {++attempted;throw std::bad_alloc{};}
        return std::pmr::new_delete_resource()->allocate(size,align);
    }
    void do_deallocate(void* p,std::size_t size,std::size_t align) override {
        std::pmr::new_delete_resource()->deallocate(p,size,align);
    }
    bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override { return this==&other; }
};
}
int main() {
    using namespace cx;
    Probe resource;
    auto bytes=Buffer::with_size(128, resource);
    bytes.bytes()[0]=std::byte{42};
    auto accepted=bytes.copy_slice(0,1);assert(accepted);
    auto absent=bytes.copy_slice(129,1);assert(!absent);
    ErrorReport report(absent.error(),"private input token","user code","secret path");
    report.set_message("secret payload");
    assert(report.record_side_effect("write","secret target",SideEffectStatus::committed,"private contents"));
    assert(report.record_side_effect("read","secret target",SideEffectStatus::partial,"private contents"));
    assert(report.add_cause(absent.error(),"secret"));assert(report.push_context({ContextKey::item_index,1234567}));
    assert(report.add_child("secret child",Error::overflow()));
    const auto detailed=report.format_tree();assert(detailed.find("secret payload")!=std::string::npos);
    bool threw=false; char public_data[256];
    resource.reject=true;
    try {(void)bytes.copy_slice(0,128);} catch(const std::bad_alloc&){threw=true;}
    assert(threw && resource.attempted==1);
    auto result=report.format_public_into(public_data);
    auto tiny=report.format_public_into(std::span(public_data).first(7));
    assert(resource.attempted==1); // even counting diagnostic bytes did not allocate
    resource.reject=false;
    assert(bytes.bytes()[0]==std::byte{42} && bytes.size()==128 && accepted->size()==1);
    const std::string_view redacted(public_data,result.written);
    assert(redacted.find("secret")==std::string::npos && redacted.find("1234567")==std::string::npos);
    assert(redacted.find("effect committed")!=std::string::npos && redacted.find("effect partial")!=std::string::npos);
    assert(redacted.find("cause cx.core.out_of_range")!=std::string::npos &&
           redacted.find("child cx.core.overflow")!=std::string::npos);
    assert(tiny.written==7 && tiny.required==result.required);
    std::cout<<"actual_allocation_failures="<<resource.attempted<<" source_survives="<<bytes.size()
             <<" partial_write=1 redacted_required="<<result.required<<'\n';
}
