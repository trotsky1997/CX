// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/service_lifecycle_context.hpp>

#include <cassert>
#include <chrono>
#include <optional>
#include <stdexcept>
#include <utility>

// Source-only local lease tests. No listener or network target is created.
int main() {
    using namespace cx::ipc;
    using namespace std::chrono;

    bool rejected = false;
    try {
        ServiceLeasePool invalid(0);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    assert(rejected);

    ServiceLeasePool pool(2);
    auto first = pool.try_acquire();
    auto second = pool.try_acquire();
    assert(first && second);
    assert(pool.in_flight() == 2);
    assert(!pool.try_acquire());
    assert(!pool.wait_until_idle(ServiceClock::now()));

    ServiceLeasePool::Lease moved(std::move(*first));
    assert(!static_cast<bool>(*first));
    assert(static_cast<bool>(moved));
    *second = std::move(moved);
    assert(!static_cast<bool>(moved));
    assert(pool.in_flight() == 1);
    second->release();
    second->release();
    assert(pool.in_flight() == 0);
    assert(pool.wait_until_idle(ServiceClock::now() + seconds(1)));

    auto last = pool.try_acquire();
    assert(last);
    pool.close();
    assert(!pool.try_acquire());
    assert(pool.in_flight() == 1);
    last.reset();
    assert(pool.wait_until_idle(ServiceClock::now() + seconds(1)));

    std::optional<ServiceLeasePool::Lease> surviving;
    {
        ServiceLeasePool temporary(1);
        surviving = temporary.try_acquire();
        assert(surviving);
    }
    assert(static_cast<bool>(*surviving));
    surviving.reset();
}
