// SPDX-License-Identifier: Apache-2.0
#include <cx/core/scalar_result.hpp>
#include <cx/core/resource.hpp>

// Native ordinary only: actual resource hooks invoke the real production
// HeapResource<T>. Counts are observable program predicates, not invented
// allocator telemetry or a claim of Strict heap/lifetime coverage.
int construction_attempts = 0;
int constructed = 0;
int destroyed = 0;
int live = 0;
struct BuildFailed {};
struct Payload {
    cx::ScalarResult result;
    Payload(int value, bool fail) : result(value) {
        ++construction_attempts;
        if (fail) throw BuildFailed{};
        ++constructed;
        ++live;
    }
    Payload(const Payload&) = delete;
    Payload& operator=(const Payload&) = delete;
    ~Payload() noexcept { ++destroyed; --live; }
};

struct Ledger {
    cx::HeapResource<Payload> heap;
    int attempts = 0;
    int acquired = 0;
    int released = 0;
    int denied = 0;
    bool closed = false;

    Payload* acquire(int value, bool fail) {
        ++attempts;
        if (closed) { ++denied; return nullptr; }
        Payload* result = heap.acquire(value, fail);
        if (result != nullptr) ++acquired;
        return result;
    }
    void release(Payload* value) noexcept {
        heap.release(value);
        ++released;
    }
};

int main() {
    using Owner = cx::ResourceOwner<Payload, Ledger>;
    Ledger origin{}, destination{};
    {
        Owner first(origin);
        Owner second(destination);
        if (!first.replace(42,false) || !second.replace(99,false)) return 1;
        for (int i = 0; i < 32; ++i) {
            if (!first.replace(42,false)) return 2;
            auto& value = first.get()->result;
            if (!value.has_value() || value.value() != 42) return 3;
            value.set_error(cx::ScalarError::overflow);
            if (value.has_value() || value.error() != cx::ScalarError::overflow) return 4;
            value.set_value(42);
            if (!value.has_value() || value.value_or(1) != 42) return 5;
            if (live != 2) return 6;
        }
        if (origin.attempts != 33 || origin.acquired != 33 || origin.released != 32 ||
            destination.attempts != 1 || destination.acquired != 1 || destination.released != 0 ||
            construction_attempts != 34 || constructed != 34 || destroyed != 32) return 7;
        auto* before = first.get();
        before->result.set_error(cx::ScalarError::invalid_shift);
        bool rejected_access = false;
        try { (void)before->result.value(); }
        catch (const cx::BadScalarResultAccess&) { rejected_access = true; }
        if (!rejected_access || before->result.has_value() ||
            before->result.error() != cx::ScalarError::invalid_shift) return 8;
        before->result.set_value(42);

        origin.closed = true;
        if (first.replace(7,false) || first.get() != before || first.get()->result.value() != 42) return 9;
        origin.closed = false;
        bool failed = false;
        try { (void)first.replace(7,true); }
        catch (const BuildFailed&) { failed = true; }
        if (!failed || first.get() != before || first.get()->result.value() != 42 ||
            origin.denied != 1 || origin.attempts != 35 || origin.acquired != 33 ||
            origin.released != 32 || construction_attempts != 35 || constructed != 34 ||
            destroyed != 32 || live != 2) return 10;

        second = static_cast<Owner&&>(first);
        if (!first.empty() || second.get() != before || &second.resource() != &origin ||
            origin.attempts != 35 || origin.acquired != 33 || destination.attempts != 1 ||
            destination.released != 1 || live != 1 || destroyed != 33) return 11;
        // Destruction must release precisely the actual original resource.
    }
    if (origin.released != 33 || origin.acquired != 33 || destination.released != 1 ||
        destination.acquired != 1 || construction_attempts != 35 || constructed != 34 ||
        destroyed != 34 || live != 0) return 12;

    // A caller-owned singleton resource never falls back to heap.
    cx::ScalarSlotResource slot;
    {
        cx::ResourceOwner<int, cx::ScalarSlotResource> owner(slot);
        if (slot.occupied() || !owner.replace(42) || !slot.occupied() || *owner.get() != 42) return 13;
        if (owner.replace(17) || *owner.get() != 42) return 14;
        owner.reset();
        if (slot.occupied() || !owner.empty()) return 15;
    }
    return 42;
}

