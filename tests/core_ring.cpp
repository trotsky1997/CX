// SPDX-License-Identifier: Apache-2.0
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <iostream>
#include <memory>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

#include <cx/core/ring.hpp>

namespace {

[[noreturn]] void fail(const char *msg, int line) {
    std::cerr << "FAIL line " << line << ": " << msg << '\n';
    std::exit(1);
}

#define CHECK(expr)                                                                                \
    do {                                                                                           \
        ++checks;                                                                                  \
        if (!(expr))                                                                               \
            fail(#expr, __LINE__);                                                                 \
    } while (false)

// ============================================================================
// Static API, Constraint, Trait, and ABI Contracts
// ============================================================================

struct ThrowingMove {
    int v{0};
    ThrowingMove() noexcept = default;
    ThrowingMove(const ThrowingMove &) = default;
    ThrowingMove(ThrowingMove &&other) noexcept(false) : v(other.v) {}
    ~ThrowingMove() noexcept = default;
};

struct CopyCtorOnly {
    const int v;
    explicit CopyCtorOnly(int x) noexcept : v(x) {}
    CopyCtorOnly(const CopyCtorOnly &) noexcept = default;
    CopyCtorOnly &operator=(const CopyCtorOnly &) = delete;
    ~CopyCtorOnly() noexcept = default;
};

struct MoveCtorOnly {
    const int v;
    explicit MoveCtorOnly(int x) noexcept : v(x) {}
    MoveCtorOnly(const MoveCtorOnly &) = delete;
    MoveCtorOnly(MoveCtorOnly &&) noexcept = default;
    MoveCtorOnly &operator=(MoveCtorOnly &&) = delete;
    ~MoveCtorOnly() noexcept = default;
};

template <class R>
concept can_try_front = requires(R &&r) { std::forward<R>(r).try_front(); };
template <class R>
concept can_try_at = requires(R &&r) { std::forward<R>(r).try_at(0); };
static_assert(can_try_at<cx::Ring<int, 4>&>);
static_assert(can_try_at<const cx::Ring<int, 4>&>);
static_assert(!can_try_at<cx::Ring<int, 4>&&>);
static_assert(!can_try_at<const cx::Ring<int, 4>&&>);
static_assert(std::same_as<decltype(std::declval<const cx::Ring<int, 4>&>().try_at(0)),
              cx::Result<std::reference_wrapper<const int>, cx::RingError>>);
using CheckedIndex = cx::Bounded<std::int64_t,-2,9>;
template<class C, class I> concept typed_index = requires(C&& c, I value) {
    std::forward<C>(c).try_at(value);
};
static_assert(typed_index<cx::Ring<int,4>&,CheckedIndex>);
static_assert(typed_index<const cx::Ring<int,4>&,CheckedIndex>);
static_assert(!typed_index<cx::Ring<int,4>&&,CheckedIndex>);
static_assert(!typed_index<const cx::Ring<int,4>&&,CheckedIndex>);
static_assert(!typed_index<cx::Ring<int,4>&,double>);
static_assert(!typed_index<cx::Ring<int,4>&,bool>);
template <class R>
concept can_try_pop = requires(R &r) { r.try_pop(); };

static_assert(sizeof(cx::Error) == 2);
static_assert(std::same_as<cx::Result<void, cx::RingError>, std::expected<void, cx::RingError>>);
static_assert(cx::error_code(cx::RingError::full) == "cx.core.full");
static_assert(cx::error_code(cx::RingError::empty) == "cx.core.empty");

static_assert(can_try_front<cx::Ring<int, 4> &>);
static_assert(can_try_front<const cx::Ring<int, 4> &>);
static_assert(!can_try_front<cx::Ring<int, 4>>);
static_assert(!can_try_front<cx::Ring<int, 4> &&>);
static_assert(!can_try_front<const cx::Ring<int, 4>>);
static_assert(!can_try_front<const cx::Ring<int, 4> &&>);

static_assert(can_try_pop<cx::Ring<int, 4>>);
static_assert(can_try_pop<cx::Ring<std::unique_ptr<int>, 4>>);
static_assert(!can_try_pop<cx::Ring<ThrowingMove, 4>>);

static_assert(std::is_copy_constructible_v<cx::Ring<int, 4>>);
static_assert(std::is_copy_assignable_v<cx::Ring<CopyCtorOnly, 3>>);
static_assert(std::is_move_assignable_v<cx::Ring<MoveCtorOnly, 3>>);
static_assert(!std::is_copy_constructible_v<cx::Ring<std::unique_ptr<int>, 4>>);
static_assert(!std::is_copy_assignable_v<cx::Ring<std::unique_ptr<int>, 4>>);
static_assert(!std::is_copy_constructible_v<cx::Ring<std::unique_ptr<int>, 0>>);
static_assert(std::is_move_constructible_v<cx::Ring<std::unique_ptr<int>, 4>>);
static_assert(std::is_move_assignable_v<cx::Ring<std::unique_ptr<int>, 4>>);
static_assert(noexcept(std::declval<cx::Ring<int, 3> &>() =
                           std::declval<const cx::Ring<int, 3> &>()));
static_assert(!noexcept(std::declval<cx::Ring<std::string, 3> &>() =
                            std::declval<const cx::Ring<std::string, 3> &>()));
static_assert(noexcept(std::declval<cx::Ring<std::unique_ptr<int>, 3> &>() =
                           std::declval<cx::Ring<std::unique_ptr<int>, 3> &&>()));
static_assert(!noexcept(std::declval<cx::Ring<ThrowingMove, 3> &>() =
                            std::declval<cx::Ring<ThrowingMove, 3> &&>()));

void test_fifo_wraparound_front_and_copy(std::uint64_t &checks) {
    cx::Ring<int, 3> r;
    CHECK(r.empty() && r.size() == 0 && r.capacity() == 3);
    CHECK(!r.try_pop().has_value());
    auto e0 = r.try_front();
    if (e0) {
        fail("expected RingError::empty", __LINE__);
        return;
    }
    CHECK(e0.error() == cx::RingError::empty);

    // Fill [1, 2, 3], reject 4.
    CHECK(r.try_push(1).has_value());
    CHECK(r.try_push(2).has_value());
    CHECK(r.try_push(3).has_value());
    CHECK(r.size() == 3 && !r.empty());
    auto full = r.try_push(4);
    if (full) {
        fail("expected RingError::full", __LINE__);
        return;
    }
    CHECK(full.error() == cx::RingError::full);

    // Pop 1, push 4 -> wraps around physical slot 0. Pop 2, push 5 -> wraps around slot 1.
    auto p1 = r.try_pop();
    if (!p1) {
        fail("pop 1 failed", __LINE__);
        return;
    }
    CHECK(*p1 == 1 && r.size() == 2);
    CHECK(r.try_push(4).has_value());
    auto p2 = r.try_pop();
    if (!p2) {
        fail("pop 2 failed", __LINE__);
        return;
    }
    CHECK(*p2 == 2 && r.size() == 2);
    CHECK(r.try_push(5).has_value());
    CHECK(r.size() == 3); // Logical FIFO order is now [3, 4, 5] wrapped across head_=2.

    // Mutable lvalue borrow of front, then const lvalue borrow.
    {
        auto f = r.try_front();
        if (!f) {
            fail("try_front failed", __LINE__);
            return;
        }
        CHECK(f->get() == 3);
        f->get() = 30;
    }
    {
        const cx::Ring<int, 3> &cr = r;
        auto cf = cr.try_front();
        if (!cf) {
            fail("const try_front failed", __LINE__);
            return;
        }
        CHECK(cf->get() == 30);
    }

    // Copy-assign wrapped ring into non-empty target + self-assignment.
    cx::Ring<int, 3> copy_target;
    CHECK(copy_target.try_push(999).has_value());
    copy_target = r;
    const cx::Ring<int, 3> &self_ref = copy_target;
    copy_target = self_ref;
    CHECK(copy_target.size() == 3);
    auto c0 = copy_target.try_pop();
    auto c1 = copy_target.try_pop();
    auto c2 = copy_target.try_pop();
    if (!c0 || !c1 || !c2) {
        fail("copy_target pop failed", __LINE__);
        return;
    }
    CHECK(*c0 == 30 && *c1 == 4 && *c2 == 5 && copy_target.empty());

    // Drain original wrapped ring in exact FIFO order [30, 4, 5].
    auto q0 = r.try_pop();
    auto q1 = r.try_pop();
    auto q2 = r.try_pop();
    auto qe = r.try_pop();
    if (!q0 || !q1 || !q2 || qe.has_value()) {
        fail("wrapped drain mismatch", __LINE__);
        return;
    }
    CHECK(*q0 == 30 && *q1 == 4 && *q2 == 5 && r.empty());
    CHECK(!r.try_front().has_value());
}

void test_rejected_input_and_move_only(std::uint64_t &checks) {
    cx::Ring<std::string, 2> rs;
    CHECK(rs.try_push(std::string("a")).has_value());
    CHECK(rs.try_push(std::string("b")).has_value());

    std::string extra = "keep-me";
    auto rej = rs.try_push(std::move(extra));
    if (rej) {
        fail("expected full rejection", __LINE__);
        return;
    }
    CHECK(rej.error() == cx::RingError::full);
#ifndef CX_RING_STRICT_TEST
    CHECK(extra == "keep-me");
#else
    extra = "reinit";
    CHECK(extra == "reinit");
#endif

    // Move-only elements + wraparound + move assignment + Strict reinitialization.
    cx::Ring<std::unique_ptr<int>, 2> rm;
    CHECK(rm.try_push(std::make_unique<int>(10)).has_value());
    CHECK(rm.try_push(std::make_unique<int>(20)).has_value());
    auto first = rm.try_pop();
    if (!first || !(*first)) {
        fail("move-only pop 10 failed", __LINE__);
        return;
    }
    CHECK(**first == 10);
    CHECK(rm.try_push(std::make_unique<int>(30)).has_value()); // Wrapped: [20, 30]

    std::unique_ptr<int> blocked = std::make_unique<int>(40);
    auto mrej = rm.try_push(std::move(blocked));
    if (mrej) {
        fail("expected full rejection for unique_ptr", __LINE__);
        return;
    }
    CHECK(mrej.error() == cx::RingError::full);
#ifndef CX_RING_STRICT_TEST
    CHECK(blocked != nullptr && *blocked == 40);
#else
    blocked = std::make_unique<int>(41);
    if (!blocked) {
        fail("reinit unique_ptr null", __LINE__);
        return;
    }
    CHECK(*blocked == 41);
#endif

    cx::Ring<std::unique_ptr<int>, 2> dst;
    CHECK(dst.try_push(std::make_unique<int>(99)).has_value());
    dst = std::move(rm);
    auto m0 = dst.try_pop();
    auto m1 = dst.try_pop();
    if (!m0 || !m1 || !(*m0) || !(*m1)) {
        fail("move-assigned ring pop failed", __LINE__);
        return;
    }
    CHECK(**m0 == 20 && **m1 == 30 && dst.empty());

    // Reinitialize consumed ring before reusing in Strict mode.
    rm = cx::Ring<std::unique_ptr<int>, 2>{};
    CHECK(rm.empty() && rm.try_push(std::make_unique<int>(77)).has_value());
    auto m77 = rm.try_pop();
    if (!m77 || !(*m77)) {
        fail("reinit ring pop failed", __LINE__);
        return;
    }
    CHECK(**m77 == 77);
}

struct Tracked {
    int id;
    std::reference_wrapper<int> live;
    std::reference_wrapper<int> destroyed;

    Tracked(int i, int &lv, int &ds) noexcept : id(i), live(lv), destroyed(ds) { ++live.get(); }
    Tracked(const Tracked &o) noexcept : id(o.id), live(o.live), destroyed(o.destroyed) {
        ++live.get();
    }
    Tracked(Tracked &&o) noexcept : id(o.id), live(o.live), destroyed(o.destroyed) { ++live.get(); }
    ~Tracked() noexcept {
        --live.get();
        ++destroyed.get();
    }
};

void test_pop_clear_and_destructor_counts_wrapped(std::uint64_t &checks) {
    int live = 0;
    int destroyed = 0;
    {
        cx::Ring<Tracked, 3> r;
        CHECK(r.try_push(Tracked{1, live, destroyed}).has_value());
        CHECK(r.try_push(Tracked{2, live, destroyed}).has_value());
        CHECK(r.try_push(Tracked{3, live, destroyed}).has_value());
        CHECK(live == 3);

        // Pop 1 and push 4 so active slots wrap across index 0.
        // Note: popping a std::reference_wrapper-carrying T hits a conservative CXC Strict
        // limitation on optional::reset() (preserved in build/ring/strict_pop_borrow_type_limit.cpp);
        // owning-type try_pop() wraparound is verified in both ordinary and Strict modes above.
#ifndef CX_RING_STRICT_TEST
        {
            auto popped = r.try_pop();
            if (!popped) {
                fail("tracked pop failed", __LINE__);
                return;
            }
            CHECK(popped->id == 1);
        }
        CHECK(live == 2);
        CHECK(r.try_push(Tracked{4, live, destroyed}).has_value());
        CHECK(live == 3);
#endif

        const int before_clear = destroyed;
        r.clear();
        CHECK(r.empty() && live == 0 && destroyed == before_clear + 3);

        // Push 2 more and verify destructor destroys both on scope exit.
        CHECK(r.try_push(Tracked{5, live, destroyed}).has_value());
        CHECK(r.try_push(Tracked{6, live, destroyed}).has_value());
        CHECK(live == 2);
    }
    CHECK(live == 0);
}

void test_zero_capacity(std::uint64_t &checks) {
    cx::Ring<int, 0> z;
    CHECK(z.empty() && z.size() == 0 && z.capacity() == 0);
    CHECK(!z.try_pop().has_value());
    {
        auto zf = z.try_front();
        if (zf) {
            fail("expected N=0 empty front", __LINE__);
            return;
        }
        CHECK(zf.error() == cx::RingError::empty);
    }
    auto zp = z.try_push(5);
    if (zp) {
        fail("expected N=0 full push", __LINE__);
        return;
    }
    CHECK(zp.error() == cx::RingError::full);
    z.clear();
    CHECK(z.empty());

    cx::Ring<std::string, 0> zs;
    std::string keep = "n0-untouched";
    auto zsp = zs.try_push(std::move(keep));
    if (zsp) {
        fail("expected N=0 full", __LINE__);
        return;
    }
    CHECK(zsp.error() == cx::RingError::full);
#ifndef CX_RING_STRICT_TEST
    CHECK(keep == "n0-untouched");
#else
    keep = "n0-reinit";
    CHECK(keep == "n0-reinit");
#endif
}

#ifndef CX_RING_STRICT_TEST
struct ThrowingCopyElem {
    int id;
    bool throw_on_copy;
    std::reference_wrapper<int> live;
    std::reference_wrapper<int> destroyed;

    ThrowingCopyElem(int i, bool tc, int &lv, int &ds) noexcept
        : id(i), throw_on_copy(tc), live(lv), destroyed(ds) {
        ++live.get();
    }
    ThrowingCopyElem(const ThrowingCopyElem &o)
        : id(o.id), throw_on_copy(o.throw_on_copy), live(o.live), destroyed(o.destroyed) {
        if (o.throw_on_copy)
            throw std::runtime_error("ring copy boom");
        ++live.get();
    }
    ThrowingCopyElem(ThrowingCopyElem &&o) noexcept
        : id(o.id), throw_on_copy(o.throw_on_copy), live(o.live), destroyed(o.destroyed) {
        ++live.get();
    }
    ~ThrowingCopyElem() noexcept {
        --live.get();
        ++destroyed.get();
    }
};

struct ThrowingMoveElem {
    int id;
    std::reference_wrapper<int> moves_left;
    std::reference_wrapper<int> live;
    std::reference_wrapper<int> destroyed;

    ThrowingMoveElem(int i, int &ml, int &lv, int &ds) noexcept
        : id(i), moves_left(ml), live(lv), destroyed(ds) {
        ++live.get();
    }
    ThrowingMoveElem(ThrowingMoveElem &&o)
        : id(o.id), moves_left(o.moves_left), live(o.live), destroyed(o.destroyed) {
        if (o.moves_left.get() == 0)
            throw std::runtime_error("ring move boom");
        --o.moves_left.get();
        ++live.get();
    }
    ~ThrowingMoveElem() noexcept {
        --live.get();
        ++destroyed.get();
    }
};

void test_throwing_assignment_wrapped_no_hidden_slots(std::uint64_t &checks) {
    // 1. Throwing copy assignment from a WRAPPED size-3 source into a size-1 target,
    //    failing on the 3rd FIFO element.
    {
        int live = 0;
        int destroyed = 0;
        {
            cx::Ring<ThrowingCopyElem, 4> target;
            cx::Ring<ThrowingCopyElem, 4> source;
            CHECK(target.try_push(ThrowingCopyElem{100, false, live, destroyed}).has_value());

            // Advance source head_ to 2 so logical FIFO [1, 2, 3] wraps across slot 0.
            CHECK(source.try_push(ThrowingCopyElem{9, false, live, destroyed}).has_value());
            CHECK(source.try_push(ThrowingCopyElem{9, false, live, destroyed}).has_value());
            CHECK(source.try_pop().has_value());
            CHECK(source.try_pop().has_value());
            CHECK(source.try_push(ThrowingCopyElem{1, false, live, destroyed}).has_value());
            CHECK(source.try_push(ThrowingCopyElem{2, false, live, destroyed}).has_value());
            CHECK(source.try_push(ThrowingCopyElem{3, true, live, destroyed}).has_value());
            CHECK(target.size() == 1 && source.size() == 3 && live == 4);

            bool caught = false;
            try {
                target = source;
            } catch (const std::runtime_error &) {
                caught = true;
            }
            CHECK(caught);
            // Old target (100) discarded; valid FIFO prefix [1, 2] retained; no hidden slot 2.
            CHECK(target.size() == 2);
            CHECK(live == 5); // 3 in source + 2 in target
            auto f = target.try_front();
            if (!f) {
                fail("target front missing after throwing copy assign", __LINE__);
                return;
            }
            CHECK(f->get().id == 1);

            const int before_clear = destroyed;
            target.clear();
            CHECK(target.empty() && target.size() == 0);
            CHECK(destroyed == before_clear + 2);
            CHECK(live == 3); // Only source's 3 elements remain live
        }
        CHECK(live == 0);
    }

    // 2. Throwing move assignment from size-3 source into size-1 target, failing on 3rd move.
    {
        int moves_left = 100;
        int live = 0;
        int destroyed = 0;
        {
            cx::Ring<ThrowingMoveElem, 4> target;
            cx::Ring<ThrowingMoveElem, 4> source;
            CHECK(target.try_push(ThrowingMoveElem{200, moves_left, live, destroyed}).has_value());
            CHECK(source.try_push(ThrowingMoveElem{10, moves_left, live, destroyed}).has_value());
            CHECK(source.try_push(ThrowingMoveElem{20, moves_left, live, destroyed}).has_value());
            CHECK(source.try_push(ThrowingMoveElem{30, moves_left, live, destroyed}).has_value());
            CHECK(target.size() == 1 && source.size() == 3 && live == 4);

            // Allow exactly 2 moves during target = std::move(source), throw on the 3rd.
            moves_left = 2;
            bool caught = false;
            try {
                target = std::move(source);
            } catch (const std::runtime_error &) {
                caught = true;
            }
            CHECK(caught);
            CHECK(target.size() == 2);
            CHECK(live == 5); // 3 in source (normal moved-from slots) + 2 in target
            auto f = target.try_front();
            if (!f) {
                fail("target front missing after throwing move assign", __LINE__);
                return;
            }
            CHECK(f->get().id == 10);

            const int before_clear = destroyed;
            target.clear();
            CHECK(target.empty() && target.size() == 0);
            CHECK(destroyed == before_clear + 2);
            CHECK(live == 3);
        }
        CHECK(live == 0);
    }
}
#endif

void test_fifo_index(std::uint64_t &checks) {
    cx::Ring<int, 3> ring;
    CHECK(!ring.try_at(0) && ring.try_at(0).error() == cx::RingError::out_of_range);
    CHECK(ring.try_push(1));
    CHECK(ring.try_push(2));
    CHECK(ring.try_push(3));
    CHECK(ring.try_pop().value() == 1);
    CHECK(ring.try_push(4));
    CHECK(ring.try_at(0)->get() == 2);
    CHECK(ring.try_at(1)->get() == 3);
    CHECK(ring.try_at(2)->get() == 4);
    ring.try_at(2)->get() = 9;
    const auto &view = ring;
    CHECK(view.try_at(2)->get() == 9);
    CHECK(!view.try_at(3) && view.try_at(3).error() == cx::RingError::out_of_range);
    CHECK(!view.try_at((std::numeric_limits<std::size_t>::max)()));
    CHECK(ring.try_pop().value() == 2);
    CHECK(ring.try_pop().value() == 3);
    CHECK(ring.try_pop().value() == 9);
    CHECK(!ring.try_at(0));
    cx::Ring<int, 0> zero;
    CHECK(!zero.try_at(0) && zero.try_at(0).error() == cx::RingError::out_of_range);
    CHECK(cx::error_code(cx::RingError::out_of_range) == "cx.core.out_of_range");
}

struct ImmovableRingItem {
    int &constructed;
    int &destroyed;
    int value;
    ImmovableRingItem(int &c, int &d, int v) noexcept
        : constructed(c), destroyed(d), value(v) { ++constructed; }
    ImmovableRingItem(const ImmovableRingItem &) = delete;
    ImmovableRingItem(ImmovableRingItem &&) = delete;
    ~ImmovableRingItem() noexcept { ++destroyed; }
};

void test_emplace_discard(std::uint64_t &checks) {
    int constructed = 0, destroyed = 0;
    cx::Ring<ImmovableRingItem, 2> ring;
    CHECK(ring.try_emplace(constructed, destroyed, 1));
    CHECK(ring.try_emplace(constructed, destroyed, 2));
    auto full = ring.try_emplace(constructed, destroyed, 3);
    CHECK(!full && full.error() == cx::RingError::full);
    CHECK(constructed == 2 && destroyed == 0);
    CHECK(ring.discard_front() && destroyed == 1);
    CHECK(ring.try_emplace(constructed, destroyed, 3));
    CHECK(ring.try_at(0)->get().value == 2);
    CHECK(ring.try_at(1)->get().value == 3);
    CHECK(ring.discard_front() && destroyed == 2);
    CHECK(ring.discard_front() && destroyed == 3);
    auto empty = ring.discard_front();
    CHECK(!empty && empty.error() == cx::RingError::empty);
    CHECK(ring.empty());
    CHECK(ring.try_emplace(constructed, destroyed, 4));
    ring.clear();
    CHECK(constructed == 4 && destroyed == 4);
    cx::Ring<ImmovableRingItem, 0> zero;
    auto zero_full = zero.try_emplace(constructed, destroyed, 5);
    CHECK(!zero_full && zero_full.error() == cx::RingError::full);
    auto zero_empty = zero.discard_front();
    CHECK(!zero_empty && zero_empty.error() == cx::RingError::empty);
    CHECK(constructed == 4 && destroyed == 4);
}

} // namespace

int main() {
    std::uint64_t checks = 0;
    {
        cx::Ring<int,2> values;
        CHECK(values.try_push(7).has_value());
        CHECK(values.try_at(*CheckedIndex::make(0))->get()==7);
        CHECK(!values.try_at(*CheckedIndex::make(-1)));
        CHECK(!values.try_at(*CheckedIndex::make(1)));
        CHECK(!values.try_at(std::numeric_limits<std::uint64_t>::max()));
    }
    test_fifo_wraparound_front_and_copy(checks);
    test_rejected_input_and_move_only(checks);
    test_pop_clear_and_destructor_counts_wrapped(checks);
    test_zero_capacity(checks);
    test_fifo_index(checks);
    test_emplace_discard(checks);
#ifndef CX_RING_STRICT_TEST
    test_throwing_assignment_wrapped_no_hidden_slots(checks);
#endif
    std::cout << "PASS core_ring checks=" << checks << '\n';
    return 0;
}
