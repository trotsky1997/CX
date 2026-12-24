// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/device_budget.hpp>
#include <atomic>
#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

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
} // namespace

int main() {
    test_accounting();
    test_moves_and_lifetime();
    test_arithmetic();
    test_resources_without_cuda();
    test_shared_threads();
}
