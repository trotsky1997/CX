// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/device_budget.hpp>
#include <atomic>
#include <cstdlib>
#include <limits>
#include <new>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

// Deterministic test-only heap hook for actual storage acquisition/release.
// Only armed during the single-threaded native buffer test.
namespace {
cx::tensor::DeviceBudget* observed_budget=nullptr;
std::size_t allocation_charge=0,deallocation_charge=0;
unsigned allocation_count=0;
void* observed_pointer=nullptr;
bool inject_failure=false;
constexpr std::size_t probe_bytes=1024;
}
void* operator new(std::size_t size) {
    if(observed_budget && size==probe_bytes){
        allocation_charge=observed_budget->used();
        ++allocation_count;
        if(inject_failure)throw std::bad_alloc();
        observed_pointer=std::malloc(size);
        if(observed_pointer)return observed_pointer;
        throw std::bad_alloc();
    }
    if(auto ptr=std::malloc(size?size:1))return ptr;
    throw std::bad_alloc();
}
void operator delete(void* ptr) noexcept {
    if(observed_budget && ptr && ptr==observed_pointer){
        deallocation_charge=observed_budget->used();
        observed_pointer=nullptr;
    }
    std::free(ptr);
}
void operator delete(void* ptr,std::size_t) noexcept {::operator delete(ptr);}
namespace {
using namespace cx::tensor;

void require(bool condition) {
    if (!condition) std::abort();
}

static_assert(!std::is_copy_constructible_v<BudgetReservation>);
static_assert(!std::is_copy_assignable_v<BudgetReservation>);
static_assert(std::is_nothrow_move_constructible_v<BudgetReservation>);
static_assert(std::is_nothrow_move_assignable_v<BudgetReservation>);
static_assert(!std::is_copy_constructible_v<BudgetedCudaBuffer>);
static_assert(std::is_nothrow_move_constructible_v<BudgetedCudaBuffer>);
static_assert(std::is_nothrow_move_assignable_v<BudgetedCudaBuffer>);

void test_accounting() {
    DeviceBudget budget(100);
    DeviceBudget shared = budget;
    require(budget.resource() == BudgetResource::cpu());
    require(budget.limit() == 100 && budget.used() == 0 && budget.available() == 100);
    auto a = budget.reserve(60);
    require(a.has_value() && a->valid() && a->size() == 60);
    require(a->resource() == BudgetResource::cpu());
    require(shared.used() == 60 && shared.available() == 40);
    require(!shared.reserve(41));
    auto b = shared.reserve(40);
    require(b.has_value() && budget.used() == 100);
    auto zero = budget.reserve(0);
    require(zero.has_value() && zero->valid() && zero->size() == 0);
    require(!budget.reserve(1));
    a->release();
    a->release();
    require(!a->valid() && !a->resource() && a->size() == 0);
    require(shared.used() == 40);
    b.reset();
    zero.reset();
    require(budget.used() == 0);
}

void test_moves_and_lifetime() {
    DeviceBudget budget(20);
    auto first = budget.reserve(7);
    auto second = budget.reserve(9);
    require(first && second);
    BudgetReservation moved(std::move(*first));
    require(!first->valid() && moved.size() == 7 && budget.used() == 16);
    moved = std::move(*second);
    require(!second->valid() && moved.size() == 9 && budget.used() == 9);
    moved = std::move(moved);
    require(moved.valid() && budget.used() == 9);
    moved.release();
    require(budget.used() == 0);

    BudgetReservation survivor;
    {
        DeviceBudget temporary(12, BudgetResource::cuda(3));
        auto reservation = temporary.reserve(12);
        require(reservation.has_value());
        survivor = std::move(*reservation);
    }
    require(survivor.valid() && survivor.size() == 12);
    require(survivor.resource() == BudgetResource::cuda(3));
    survivor.release();
    require(!survivor.valid());
}

void test_arithmetic() {
    constexpr auto maximum = std::numeric_limits<std::size_t>::max();
    DeviceBudget budget(maximum);
    auto a = budget.reserve(maximum - 1);
    require(a && budget.available() == 1);
    require(!budget.reserve(2));
    auto b = budget.reserve(1);
    require(b && budget.used() == maximum && budget.available() == 0);
    require(!budget.reserve(maximum));
    a.reset();
    require(budget.used() == 1 && budget.available() == maximum - 1);
    b.reset();
    require(budget.used() == 0);
    DeviceBudget empty(0);
    require(empty.reserve(0).has_value());
    require(!empty.reserve(1));
}

void test_resources_without_cuda() {
    bool rejected = false;
    try { DeviceBudget invalid(1, BudgetResource::cuda(-1)); }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected);
    rejected = false;
    try { DeviceBudget invalid(1, {BudgetResourceKind::cpu, 0}); }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected);
    DeviceBudget cpu(32);
    DeviceBudget cuda(32, BudgetResource::cuda(2));
    require(cpu.used()==0 && cuda.used()==0);
}

void test_shared_threads() {
    DeviceBudget budget(4);
    std::atomic<int> ready{0};
    std::atomic<int> finished{0};
    std::atomic<int> acquired{0};
    std::vector<std::thread> threads;
    for (int i = 0; i < 12; ++i) {
        threads.emplace_back([budget, &ready, &finished, &acquired] {
            ready.fetch_add(1);
            while (ready.load() != 12) std::this_thread::yield();
            auto reservation = budget.reserve(1);
            if (reservation) acquired.fetch_add(1);
            finished.fetch_add(1);
            while (finished.load() != 12) std::this_thread::yield();
        });
    }
    for (auto& thread : threads) thread.join();
    require(acquired.load() == 4 && budget.used() == 0);
}
void test_actual_cpu_buffer() {
    static_assert(!std::is_copy_constructible_v<BudgetedCpuBuffer>);
    static_assert(std::is_nothrow_move_constructible_v<BudgetedCpuBuffer>);
    static_assert(std::is_nothrow_move_assignable_v<BudgetedCpuBuffer>);
    DeviceBudget budget(2048);
    auto other=budget.reserve(16);require(bool(other));
    observed_budget=&budget;
    inject_failure=true;
    auto failed=BudgetedCpuBuffer::allocate(budget,probe_bytes);
    inject_failure=false;
    require(!failed && allocation_count==1 && allocation_charge==1040 && budget.used()==16);
    auto owner=BudgetedCpuBuffer::allocate(budget,probe_bytes);
    require(owner && owner->valid() && owner->size()==probe_bytes);
    require(allocation_count==2 && allocation_charge==1040 && budget.used()==1040);
    owner->bytes()[1]=std::byte{0x72};
    auto second=BudgetedCpuBuffer::allocate(budget,8);require(bool(second));
    second->bytes()[0]=std::byte{0x43};
    BudgetedCpuBuffer moved(std::move(*owner));
    require(!owner->valid()&&moved.bytes()[1]==std::byte{0x72});
    moved=std::move(*second);
    require(!second->valid()&&moved.bytes()[0]==std::byte{0x43});
    // Old 1024 allocation must be freed while old and new charges are live.
    require(deallocation_charge==1048 && observed_pointer==nullptr && budget.used()==24);
    moved.release();moved.release();require(!moved.valid()&&budget.used()==16);
    observed_budget=nullptr;
    require(!BudgetedCpuBuffer::allocate(budget,2048));
    require(!BudgetedCpuBuffer::allocate(budget,16,15));
    DeviceBudget cuda_label(32,BudgetResource::cuda(0));
    require(!BudgetedCpuBuffer::allocate(cuda_label,1));
    {
        auto zero=BudgetedCpuBuffer::allocate(budget,0);
        require(zero&&zero->valid()&&zero->size()==0);
        require(budget.used()==16);
    }
    require(budget.used()==16);
    other.reset();require(budget.used()==0);
}

} // namespace

int main() {
    test_accounting();
    test_moves_and_lifetime();
    test_arithmetic();
    test_resources_without_cuda();
    test_actual_cpu_buffer();
    test_shared_threads();
}
