#include <cx/core/scalar_static_vec.hpp>
#include <cx/core/scalar_ring.hpp>

int main() {
    cx::ScalarStaticVec vec;
    cx::ScalarRing ring;
    if (vec.maximum_capacity() != 16 || ring.maximum_capacity() != 16 ||
        vec.capacity() != 16 || ring.capacity() != 16) return 1;

    if (sizeof(cx::ScalarCollectionStorage) != 16 * sizeof(int) ||
        sizeof(vec) != 18 * sizeof(int) || sizeof(ring) != 19 * sizeof(int)) return 19;
    int pushes = 0, reads = 0, pops = 0, full_refusals = 0, empty_refusals = 0;

    // Every supported logical capacity, including zero, has actual fill,
    // full refusal, logical range checks, drain and invariants.
    for (int cap = 0; cap <= 16; ++cap) {
        if (!vec.try_set_capacity(cap) || !ring.try_set_capacity(cap)) return 2;
        if (vec.try_set_capacity(-1) || ring.try_set_capacity(-1) ||
            vec.try_set_capacity(17) || ring.try_set_capacity(17)) return 3;
        if (vec.capacity() != cap || ring.capacity() != cap) return 4;
        for (int i = 0; i < cap; ++i) {
            if (!vec.try_push(i + 10) || !ring.try_push(i + 10)) return 5;
            pushes += 2;
            if (vec.try_set_capacity(0) || ring.try_set_capacity(0)) return 6;
        }
        if (!vec.full() || !ring.full() || vec.try_push(999) || ring.try_push(999) ||
            vec.size() != cap || ring.size() != cap) return 7;
        full_refusals += 2;
        cx::ScalarResult vg = vec.try_at(-1);
        cx::ScalarResult rg = ring.try_at(cap);
        if (vg.has_value() || rg.has_value() ||
            vg.error() != cx::ScalarError::out_of_range ||
            rg.error() != cx::ScalarError::out_of_range) return 8;
        for (int i = 0; i < cap; ++i) {
            cx::ScalarResult a = vec.try_at(i);
            cx::ScalarResult b = ring.try_at(i);
            if (!a.has_value() || !b.has_value() ||
                a.value() != i + 10 || b.value() != i + 10) return 9;
            reads += 2;
        }
        for (int i = 0; i < cap; ++i) {
            cx::ScalarResult a = vec.try_pop();
            cx::ScalarResult b = ring.try_pop();
            if (!a.has_value() || !b.has_value() ||
                a.value() != cap - i - 1 + 10 || b.value() != i + 10) return 10;
            pops += 2;
        }
        cx::ScalarResult vp = vec.try_pop();
        cx::ScalarResult rp = ring.try_pop();
        if (!vec.empty() || !ring.empty() || vp.has_value() || rp.has_value() ||
            vp.error() != cx::ScalarError::out_of_range ||
            rp.error() != cx::ScalarError::out_of_range) return 11;
        empty_refusals += 2;
    }

    // The sums are checked by the actual executable; counts accumulate only
    // after the corresponding real operations succeeded/refused as expected.
    if (pushes != 272 || reads != 272 || pops != 272 ||
        full_refusals != 34 || empty_refusals != 34) return 20;

    // Physical wrap with distinct values, not constant-only final result.
    if (!ring.try_set_capacity(4) || !ring.try_push(11) || !ring.try_push(12) ||
        !ring.try_push(13) || !ring.try_push(14)) return 12;
    cx::ScalarResult first = ring.try_pop();
    cx::ScalarResult second = ring.try_pop();
    if (first.value_or(-1) != 11 || second.value_or(-1) != 12 ||
        !ring.try_push(17) || !ring.try_push(42) || ring.try_push(99)) return 13;

    // Owning copy is independent; scalar value results remain valid after
    // clear, copy/move source mutation, and further physical slot reuse.
    cx::ScalarRing copied = ring;
    ring.clear();
    if (!ring.try_push(99) || copied.size() != 4) return 14;
    cx::ScalarResult c0 = copied.try_pop();
    cx::ScalarResult c1 = copied.try_pop();
    cx::ScalarResult c2 = copied.try_pop();
    cx::ScalarResult c3 = copied.try_pop();
    if (c0.value_or(-1) != 13 || c1.value_or(-1) != 14 ||
        c2.value_or(-1) != 17 || c3.value_or(-1) != 42 ||
        !copied.empty()) return 15;

    if (!vec.try_set_capacity(2) || !vec.try_push(7) || !vec.try_push(42)) return 16;
    cx::ScalarStaticVec moved = static_cast<cx::ScalarStaticVec&&>(vec);
    vec.clear();
    if (!vec.try_push(17) || moved.size() != 2) return 17;
    cx::ScalarResult own = moved.try_pop();
    moved.clear();
    if (!moved.try_push(23) || own.value_or(-1) != 42) return 18;
    return c3.value_or(-1);
}
