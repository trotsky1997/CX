// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/device_budget.hpp>
#include <array>
#include <cassert>
#include <cstdio>
using namespace cx::tensor;
int main() {
    auto devices=cuda_device_count();if(!devices)return 1;if(!*devices)return 77;
    DeviceBudget budget(16,BudgetResource::cuda(0));
    auto a=BudgetedCudaBuffer::allocate(budget,12),b=BudgetedCudaBuffer::allocate(budget,4);
    assert(a&&b&&budget.used()==16);
    assert(!BudgetedCudaBuffer::allocate(budget,1)&&budget.used()==16);
    std::array<std::byte,12> src{};src.back()=std::byte{217};
    assert(a->upload(src));*b=std::move(*a);
    assert(budget.used()==12 && b->size()==12);
    std::array<std::byte,12> dst{};assert(b->download(dst)&&dst==src);
    assert(b->release()&&budget.used()==0);
    std::puts("CUDA budget: peak=16 moved=12 readback=12 release=0");
}
