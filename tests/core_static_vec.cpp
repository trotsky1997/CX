// SPDX-License-Identifier: Apache-2.0
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

#include <cx/core/static_vec.hpp>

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

template <class V>
concept has_subscript = requires(V &v) { v[0]; };
template <class V>
concept can_try_at = requires(V &&v) { std::forward<V>(v).try_at(0); };
using CheckedIndex = cx::Bounded<std::int64_t,-2,9>;
template<class C, class I> concept typed_index = requires(C&& c, I value) {
    std::forward<C>(c).try_at(value);
};
static_assert(typed_index<cx::StaticVec<int,4>&,CheckedIndex>);
static_assert(typed_index<const cx::StaticVec<int,4>&,CheckedIndex>);
static_assert(!typed_index<cx::StaticVec<int,4>&&,CheckedIndex>);
static_assert(!typed_index<const cx::StaticVec<int,4>&&,CheckedIndex>);
static_assert(!typed_index<cx::StaticVec<int,4>&,double>);
static_assert(!typed_index<cx::StaticVec<int,4>&,bool>);
template <class V>
concept can_try_pop = requires(V &v) { v.try_pop(); };

static_assert(sizeof(cx::Error) == 2);
static_assert(std::same_as<cx::Result<void, cx::StaticVecError>,
                           std::expected<void, cx::StaticVecError>>);
static_assert(cx::error_code(cx::StaticVecError::full) == "cx.core.full");
static_assert(cx::error_code(cx::StaticVecError::out_of_range) == "cx.core.out_of_range");

static_assert(!has_subscript<cx::StaticVec<int, 4>>);
static_assert(!has_subscript<const cx::StaticVec<int, 4>>);
static_assert(can_try_at<cx::StaticVec<int, 4> &>);
static_assert(can_try_at<const cx::StaticVec<int, 4> &>);
static_assert(!can_try_at<cx::StaticVec<int, 4>>);
static_assert(!can_try_at<cx::StaticVec<int, 4> &&>);
static_assert(!can_try_at<const cx::StaticVec<int, 4>>);
static_assert(!can_try_at<const cx::StaticVec<int, 4> &&>);

static_assert(can_try_pop<cx::StaticVec<int, 4>>);
static_assert(can_try_pop<cx::StaticVec<std::unique_ptr<int>, 4>>);
static_assert(!can_try_pop<cx::StaticVec<ThrowingMove, 4>>);

static_assert(std::is_copy_constructible_v<cx::StaticVec<int, 4>>);
static_assert(!std::is_copy_constructible_v<cx::StaticVec<std::unique_ptr<int>, 4>>);
static_assert(!std::is_copy_assignable_v<cx::StaticVec<std::unique_ptr<int>, 4>>);
static_assert(!std::is_copy_constructible_v<cx::StaticVec<std::unique_ptr<int>, 0>>);
static_assert(std::is_move_constructible_v<cx::StaticVec<std::unique_ptr<int>, 4>>);
static_assert(std::is_move_assignable_v<cx::StaticVec<std::unique_ptr<int>, 4>>);
static_assert(std::is_copy_assignable_v<cx::StaticVec<CopyCtorOnly, 3>>);
static_assert(std::is_move_assignable_v<cx::StaticVec<MoveCtorOnly, 3>>);
static_assert(!std::is_copy_assignable_v<cx::StaticVec<MoveCtorOnly, 3>>);
static_assert(noexcept(std::declval<cx::StaticVec<int, 3> &>() =
                           std::declval<const cx::StaticVec<int, 3> &>()));
static_assert(!noexcept(std::declval<cx::StaticVec<std::string, 3> &>() =
                            std::declval<const cx::StaticVec<std::string, 3> &>()));
static_assert(noexcept(std::declval<cx::StaticVec<std::unique_ptr<int>, 3> &>() =
                           std::declval<cx::StaticVec<std::unique_ptr<int>, 3> &&>()));
static_assert(!noexcept(std::declval<cx::StaticVec<ThrowingMove, 3> &>() =
                            std::declval<cx::StaticVec<ThrowingMove, 3> &&>()));
static_assert(noexcept(std::declval<cx::StaticVec<int, 4> &>().try_push(1)));
static_assert(!noexcept(std::declval<cx::StaticVec<std::string, 4> &>().try_push("alloc")));

struct EmplaceOnly {
    int value;
    explicit EmplaceOnly(int& constructed, int a, int b) noexcept : value(a + b) { ++constructed; }
    EmplaceOnly(const EmplaceOnly&) = delete;
    EmplaceOnly(EmplaceOnly&&) = delete;
};
static_assert(noexcept(std::declval<cx::StaticVec<EmplaceOnly, 1>&>().try_emplace(
    std::declval<int&>(), 2, 3)));

void test_emplacement(std::uint64_t &checks) {
    int constructed = 0;
    cx::StaticVec<EmplaceOnly, 2> vec;
    CHECK(vec.try_emplace(constructed, 2, 3).has_value());
    CHECK(vec.try_emplace(constructed, 4, 5).has_value());
    CHECK(constructed == 2 && vec.size() == 2);
    CHECK(vec.try_at(0)->get().value == 5 && vec.try_at(1)->get().value == 9);
    const auto full = vec.try_emplace(constructed, 6, 7);
    CHECK(!full && full.error() == cx::StaticVecError::full && constructed == 2);
    auto previous=vec.try_at(0);
    CHECK(vec.discard_back().has_value());
    CHECK(vec.size()==1 && previous->get().value==5 && !vec.try_at(1));
    CHECK(vec.try_emplace(constructed, 1, 1).has_value() && constructed == 3);
    CHECK(vec.discard_back().has_value());
    CHECK(vec.discard_back().has_value());
    auto empty=vec.discard_back();
    CHECK(!empty && empty.error()==cx::StaticVecError::empty);
    vec.clear();
    CHECK(vec.empty());
    cx::StaticVec<EmplaceOnly, 0> none;
    const auto rejected = none.try_emplace(constructed, 1, 1);
    CHECK(!rejected && rejected.error() == cx::StaticVecError::full && constructed == 3);
    auto absent=none.discard_back();
    CHECK(!absent && absent.error()==cx::StaticVecError::empty);
}

void test_order_capacity_and_const_borrow(std::uint64_t &checks) {
    cx::StaticVec<int, 3> v;
    CHECK(v.empty());
    CHECK(v.size() == 0);
    CHECK(v.capacity() == 3);
    CHECK(!v.try_pop().has_value());
    CHECK(!v.try_at(0).has_value());

    CHECK(v.try_push(10).has_value());
    CHECK(v.try_push(20).has_value());
    CHECK(v.try_push(30).has_value());
    CHECK(v.size() == 3 && !v.empty());

    const auto full = v.try_push(40);
    if (full) {
        fail("expected StaticVecError::full", __LINE__);
        return;
    }
    CHECK(full.error() == cx::StaticVecError::full);
    CHECK(v.size() == 3);

    // Mutable lvalue borrow.
    {
        auto slot1 = v.try_at(1);
        if (!slot1) {
            fail("try_at(1) failed", __LINE__);
            return;
        }
        CHECK(slot1->get() == 20);
        slot1->get() = 25;
    }

    // Const lvalue borrow and out-of-range check.
    {
        const cx::StaticVec<int, 3> &cv = v;
        auto c0 = cv.try_at(0);
        auto c1 = cv.try_at(1);
        auto c2 = cv.try_at(2);
        auto c3 = cv.try_at(3);
        if (!c0 || !c1 || !c2 || c3) {
            fail("const try_at mismatch", __LINE__);
            return;
        }
        CHECK(c0->get() == 10 && c1->get() == 25 && c2->get() == 30);
        CHECK(c3.error() == cx::StaticVecError::out_of_range);
    }

    // Explicit copy assignment (including self-assignment) exercised in both ordinary and Strict.
    cx::StaticVec<int, 3> copy_target;
    CHECK(copy_target.try_push(99).has_value());
    copy_target = v;
    CHECK(copy_target.size() == 3);
    {
        const cx::StaticVec<int, 3> &ct = copy_target;
        auto a0 = ct.try_at(0);
        auto a2 = ct.try_at(2);
        if (!a0 || !a2) {
            fail("copy_target try_at failed", __LINE__);
            return;
        }
        CHECK(a0->get() == 10 && a2->get() == 30);
    }
    const cx::StaticVec<int, 3> &self_const = copy_target;
    copy_target = self_const;
    CHECK(copy_target.size() == 3);

    // LIFO pop order and empty pop.
    auto p2 = v.try_pop();
    auto p1 = v.try_pop();
    auto p0 = v.try_pop();
    auto pe = v.try_pop();
    if (!p2 || !p1 || !p0 || pe.has_value()) {
        fail("pop sequence mismatch", __LINE__);
        return;
    }
    CHECK(*p2 == 30 && *p1 == 25 && *p0 == 10);
    CHECK(v.empty() && v.size() == 0);
}

void test_rejected_move_source_and_move_only(std::uint64_t &checks) {
    cx::StaticVec<std::string, 2> v;
    CHECK(v.try_push(std::string("first")).has_value());
    CHECK(v.try_push(std::string("second")).has_value());

    std::string extra = "must-remain-intact";
    auto full = v.try_push(std::move(extra));
    if (full) {
        fail("expected full rejection for string", __LINE__);
        return;
    }
    CHECK(full.error() == cx::StaticVecError::full);
#ifndef CX_STATIC_VEC_STRICT_TEST
    // Ordinary C++23 directly verifies the rejected move source was untouched.
    CHECK(extra == "must-remain-intact");
#else
    // Strict mode requires reinitialization after std::move before reading.
    extra = "reinitialized";
    CHECK(extra == "reinitialized");
#endif

    // Move-only elements (std::unique_ptr<int>) + container move + reinitialization.
    cx::StaticVec<std::unique_ptr<int>, 2> mv;
    CHECK(mv.try_push(std::make_unique<int>(101)).has_value());
    CHECK(mv.try_push(std::make_unique<int>(202)).has_value());

    std::unique_ptr<int> rejected_ptr = std::make_unique<int>(303);
    auto mv_full = mv.try_push(std::move(rejected_ptr));
    if (mv_full) {
        fail("expected full rejection for unique_ptr", __LINE__);
        return;
    }
    CHECK(mv_full.error() == cx::StaticVecError::full);
#ifndef CX_STATIC_VEC_STRICT_TEST
    CHECK(rejected_ptr != nullptr && *rejected_ptr == 303);
#else
    rejected_ptr = std::make_unique<int>(404);
    if (!rejected_ptr) {
        fail("reinitialized unique_ptr is null", __LINE__);
        return;
    }
    CHECK(*rejected_ptr == 404);
#endif

    // Move entire StaticVec<unique_ptr<int>, 2>, then reinitialize consumed source before reuse.
    cx::StaticVec<std::unique_ptr<int>, 2> dst = std::move(mv);
    auto top = dst.try_pop();
    auto bot = dst.try_pop();
    if (!top || !bot || !(*top) || !(*bot)) {
        fail("moved StaticVec pop failed", __LINE__);
        return;
    }
    CHECK(**top == 202 && **bot == 101 && dst.empty());

    mv = cx::StaticVec<std::unique_ptr<int>, 2>{};
    CHECK(mv.empty() && mv.try_push(std::make_unique<int>(505)).has_value());
    // Explicit move assignment into non-empty target exercised in both ordinary and Strict.
    cx::StaticVec<std::unique_ptr<int>, 2> move_target;
    CHECK(move_target.try_push(std::make_unique<int>(1)).has_value());
    CHECK(move_target.try_push(std::make_unique<int>(2)).has_value());
    move_target = std::move(mv);
    CHECK(move_target.size() == 1);
    auto p505 = move_target.try_pop();
    if (!p505 || !(*p505)) {
        fail("move-assigned StaticVec pop failed", __LINE__);
        return;
    }
    CHECK(**p505 == 505 && move_target.empty());
}

struct Tracked {
    int id;
    std::reference_wrapper<int> destroyed;

    Tracked(int i, int &d) noexcept : id(i), destroyed(d) {}
    Tracked(const Tracked &) = default;
    Tracked(Tracked &&) noexcept = default;
    ~Tracked() noexcept { ++destroyed.get(); }
};

void test_clear_and_destructor_counts(std::uint64_t &checks) {
    int destroyed = 0;
    {
        cx::StaticVec<Tracked, 4> v;
        CHECK(v.try_push(Tracked{1, destroyed}).has_value());
        CHECK(v.try_push(Tracked{2, destroyed}).has_value());
        CHECK(v.try_push(Tracked{3, destroyed}).has_value());
        // The 3 temporary Tracked arguments were destroyed after move-construction into slots.
        const int before_clear = destroyed;
        v.clear();
        CHECK(v.empty() && v.size() == 0);
        CHECK(destroyed == before_clear + 3);

        // Push 2 more and let ~StaticVec destroy them when leaving scope.
        CHECK(v.try_push(Tracked{4, destroyed}).has_value());
        CHECK(v.try_push(Tracked{5, destroyed}).has_value());
        CHECK(v.size() == 2);
    }
    // 3 temporaries + 3 cleared + 2 temporaries + 2 destroyed on scope exit = 10 total.
    CHECK(destroyed == 10);
}

void test_zero_capacity(std::uint64_t &checks) {
    cx::StaticVec<int, 0> z;
    CHECK(z.empty());
    CHECK(z.size() == 0);
    CHECK(z.capacity() == 0);
    CHECK(!z.try_pop().has_value());
    auto z_at = z.try_at(0);
    if (z_at) {
        fail("expected out_of_range on N=0", __LINE__);
        return;
    }
    CHECK(z_at.error() == cx::StaticVecError::out_of_range);

    auto z_push = z.try_push(7);
    if (z_push) {
        fail("expected full on N=0", __LINE__);
        return;
    }
    CHECK(z_push.error() == cx::StaticVecError::full);
    z.clear();
    CHECK(z.empty());

    cx::StaticVec<std::string, 0> zs;
    std::string keep = "untouched-n0";
    auto zs_push = zs.try_push(std::move(keep));
    if (zs_push) {
        fail("expected full on N=0 string", __LINE__);
        return;
    }
    CHECK(zs_push.error() == cx::StaticVecError::full);
#ifndef CX_STATIC_VEC_STRICT_TEST
    CHECK(keep == "untouched-n0");
#else
    keep = "reinit-n0";
    CHECK(keep == "reinit-n0");
#endif
}

#ifndef CX_STATIC_VEC_STRICT_TEST
struct ThrowingCtor {
    int value;
    explicit ThrowingCtor(int v) : value(v) {
        if (v < 0)
            throw std::runtime_error("boom");
    }
    ThrowingCtor(ThrowingCtor &&) noexcept = default;
    ~ThrowingCtor() noexcept = default;
};

void test_throwing_element_constructor(std::uint64_t &checks) {
    cx::StaticVec<ThrowingCtor, 3> v;
    CHECK(v.try_push(11).has_value());
    CHECK(v.size() == 1);

    bool caught = false;
    try {
        (void)v.try_push(-1);
    } catch (const std::runtime_error &) {
        caught = true;
    }
    CHECK(caught);
    // Container shape preserved: size still 1, slot 0 intact, slot 1 usable for next push.
    CHECK(v.size() == 1);
    auto s0 = v.try_at(0);
    if (!s0) {
        fail("slot 0 missing after failed emplace", __LINE__);
        return;
    }
    CHECK(s0->get().value == 11);
    CHECK(!v.try_at(1).has_value());

    CHECK(v.try_push(22).has_value());
    CHECK(v.size() == 2);
    auto s1 = v.try_at(1);
    if (!s1) {
        fail("slot 1 missing after recovery push", __LINE__);
        return;
    }
    CHECK(s1->get().value == 22);
}

struct ThrowingAssignElem {
    int id;
    bool throw_on_copy;
    bool throw_on_move;
    std::reference_wrapper<int> live;
    std::reference_wrapper<int> destroyed;

    ThrowingAssignElem(int i, bool tc, bool tm, int &lv, int &ds) noexcept
        : id(i), throw_on_copy(tc), throw_on_move(tm), live(lv), destroyed(ds) {
        ++live.get();
    }

    ThrowingAssignElem(const ThrowingAssignElem &other)
        : id(other.id), throw_on_copy(other.throw_on_copy), throw_on_move(other.throw_on_move),
          live(other.live), destroyed(other.destroyed) {
        if (other.throw_on_copy)
            throw std::runtime_error("copy boom");
        ++live.get();
    }

    ThrowingAssignElem(ThrowingAssignElem &&other)
        : id(other.id), throw_on_copy(other.throw_on_copy), throw_on_move(other.throw_on_move),
          live(other.live), destroyed(other.destroyed) {
        if (other.throw_on_move)
            throw std::runtime_error("move boom");
        ++live.get();
    }

    ~ThrowingAssignElem() noexcept {
        --live.get();
        ++destroyed.get();
    }
};

void test_throwing_copy_and_move_assignment(std::uint64_t &checks) {
    // 1. Throwing copy assignment: target old size 1, source size 3, throws on 3rd copy.
    {
        int live = 0;
        int destroyed = 0;
        {
            cx::StaticVec<ThrowingAssignElem, 4> target;
            cx::StaticVec<ThrowingAssignElem, 4> source;
            CHECK(target.try_push(ThrowingAssignElem{100, false, false, live, destroyed}).has_value());
            CHECK(source.try_push(ThrowingAssignElem{1, false, false, live, destroyed}).has_value());
            CHECK(source.try_push(ThrowingAssignElem{2, false, false, live, destroyed}).has_value());
            CHECK(source.try_push(ThrowingAssignElem{3, true, false, live, destroyed}).has_value());
            CHECK(target.size() == 1 && source.size() == 3 && live == 4);

            bool caught = false;
            try {
                target = source;
            } catch (const std::runtime_error &) {
                caught = true;
            }
            CHECK(caught);
            // Old target element (100) was destroyed; valid copied prefix [1, 2] retained;
            // slot 2 is NOT engaged outside size_.
            CHECK(target.size() == 2);
            CHECK(live == 5); // 3 in source + 2 in target
            auto t0 = target.try_at(0);
            auto t1 = target.try_at(1);
            if (!t0 || !t1) {
                fail("copied prefix missing after throwing copy assign", __LINE__);
                return;
            }
            CHECK(t0->get().id == 1 && t1->get().id == 2);
            CHECK(!target.try_at(2).has_value());

            const int destroyed_before_clear = destroyed;
            target.clear();
            CHECK(target.empty() && target.size() == 0);
            CHECK(destroyed == destroyed_before_clear + 2);
            CHECK(live == 3); // Only source's 3 elements remain live
        }
        CHECK(live == 0);
    }

    // 2. Throwing move assignment: target old size 1, source size 3, throws on 3rd move.
    {
        int live = 0;
        int destroyed = 0;
        {
            cx::StaticVec<ThrowingAssignElem, 4> target;
            cx::StaticVec<ThrowingAssignElem, 4> source;
            CHECK(target.try_push(ThrowingAssignElem{200, false, false, live, destroyed}).has_value());
            CHECK(source.try_push(ThrowingAssignElem{10, false, false, live, destroyed}).has_value());
            CHECK(source.try_push(ThrowingAssignElem{20, false, false, live, destroyed}).has_value());
            CHECK(source.try_push(ThrowingAssignElem{30, false, false, live, destroyed}).has_value());
            auto s2 = source.try_at(2);
            if (!s2) {
                fail("source slot 2 missing", __LINE__);
                return;
            }
            s2->get().throw_on_move = true;
            CHECK(target.size() == 1 && source.size() == 3 && live == 4);

            bool caught = false;
            try {
                target = std::move(source);
            } catch (const std::runtime_error &) {
                caught = true;
            }
            CHECK(caught);
            // Old target element (200) was destroyed; valid moved prefix [10, 20] retained;
            // source slots remain present (3 in source + 2 in target = 5 live).
            CHECK(target.size() == 2);
            CHECK(live == 5);
            auto t0 = target.try_at(0);
            auto t1 = target.try_at(1);
            if (!t0 || !t1) {
                fail("moved prefix missing after throwing move assign", __LINE__);
                return;
            }
            CHECK(t0->get().id == 10 && t1->get().id == 20);
            CHECK(!target.try_at(2).has_value());

            const int destroyed_before_clear = destroyed;
            target.clear();
            CHECK(target.empty() && target.size() == 0);
            CHECK(destroyed == destroyed_before_clear + 2);
            CHECK(live == 3); // Only source's 3 elements remain live
        }
        CHECK(live == 0);
    }
}
#endif

} // namespace

int main() {
    std::uint64_t checks = 0;
    {
        cx::StaticVec<int,2> values;
        CHECK(values.try_push(7).has_value());
        CHECK(values.try_at(*CheckedIndex::make(0))->get()==7);
        CHECK(!values.try_at(*CheckedIndex::make(-1)));
        CHECK(!values.try_at(*CheckedIndex::make(1)));
        CHECK(!values.try_at(std::numeric_limits<std::uint64_t>::max()));
    }
    test_order_capacity_and_const_borrow(checks);
    test_emplacement(checks);
    test_rejected_move_source_and_move_only(checks);
    test_clear_and_destructor_counts(checks);
    test_zero_capacity(checks);
#ifndef CX_STATIC_VEC_STRICT_TEST
    test_throwing_element_constructor(checks);
    test_throwing_copy_and_move_assignment(checks);
#endif
    std::cout << "PASS core_static_vec checks=" << checks << '\n';
    return 0;
}
