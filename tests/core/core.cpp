// SPDX-License-Identifier: Apache-2.0
#include <cx/core.hpp>
#include <cx/core/async.hpp>
#include <cx/safety.hpp>
#include <cassert>
#include <bit>
#include <climits>
#include <iostream>
#include <memory_resource>
#include <optional>

namespace c = cx::core;
using Index = cx::Bounded<int,0,99>;
template<class T> concept Accepted = requires(T x) { Index::make(x); };
template<class T> concept AsyncSource = requires(c::async::Executor& ex, T t) {
    c::async::write(ex, c::Path{}, std::move(t));
};
static_assert(!Accepted<double> && !Accepted<bool> && Accepted<unsigned long long>);
static_assert(!std::default_initializable<Index> && sizeof(Index) == sizeof(int));
static_assert(!std::copy_constructible<c::Input> && std::move_constructible<c::Input>);
static_assert(AsyncSource<c::Bytes> && AsyncSource<c::Input> && !AsyncSource<c::ByteView>);
static_assert(!Index::make(ULLONG_MAX) && !Index::make(-1) && Index::make(99));
static_assert(!c::try_mul(INT_MIN, -1) && !c::try_sub(INT_MIN, 1));
static_assert(!c::try_add(UINT_MAX,1u) && !c::try_mul(ULLONG_MAX,2ull));
static_assert(cx::saturating_add(INT_MAX,1) == INT_MAX);
static_assert(!c::valid_slice(10,9,SIZE_MAX));
static_assert(!std::copy_constructible<c::Arena<4>>);
static_assert(std::is_nothrow_move_constructible_v<c::Arena<4>::Buffer>);
template<class T> concept BorrowTemporary = requires { T{}.get(0); };
static_assert(!BorrowTemporary<c::StaticVector<int, 2>>);

template<class T> void arithmetic() {
    for (int i = std::numeric_limits<T>::min(); i <= std::numeric_limits<T>::max(); ++i) {
        assert(bool(Index::make(T(i))) == (0 <= i && i < 100));
        for (int j = std::numeric_limits<T>::min(); j <= std::numeric_limits<T>::max(); ++j) {
            auto check = [](auto got, int want) {
                if (std::in_range<T>(want)) assert(got && *got == want);
                else assert(!got && got.error().kind == c::Errc::overflow);
            };
            check(c::try_add(T(i),T(j)), i+j);
            check(c::try_sub(T(i),T(j)), i-j);
            check(c::try_mul(T(i),T(j)), i*j);
        }
    }
}
// Exercise the failure path using a real allocator. This also detects a
// fallback to the process-wide default after the first generation.
class Budget final : public std::pmr::memory_resource {
    std::pmr::memory_resource* upstream_ = std::pmr::new_delete_resource();
    void* do_allocate(std::size_t n, std::size_t align) override {
        if (refuse) throw std::bad_alloc();
        auto p = upstream_->allocate(n, align);
        ++live;
        return p;
    }
    void do_deallocate(void* p, std::size_t n, std::size_t align) override {
        upstream_->deallocate(p, n, align);
        --live;
    }
    bool do_is_equal(const std::pmr::memory_resource& r) const noexcept override {
        return this == &r;
    }
public:
    bool refuse = false;
    int live = 0;
};

void generations() {
    Budget budget;
    std::optional<c::Arena<4>::Buffer> pending;
    {
        c::Arena<4> arena(budget);
        auto a = arena.allocate(2);
        auto b = arena.allocate(2);
        assert(a && b && !arena.allocate(SIZE_MAX));
        assert(a->write(1, std::byte{42}) && b->write(0, std::byte{7}));
        assert(a->read(1) == std::byte{42} && !a->write(2, std::byte{0}));
        assert(b->read(0) == std::byte{7});
        budget.refuse = true;
        bool failed = false;
        try { arena.reset(); }
        catch (const std::bad_alloc&) { failed = true; }
        assert(failed && a->read(1) == std::byte{42} && !arena.allocate(1));
        budget.refuse = false;
        arena.reset();
        assert(a->read(1).error().kind == c::Errc::expired);
        assert(b->write(1, std::byte{0}).error().kind == c::Errc::expired);
        auto buffer = arena.allocate(4);
        assert(buffer && buffer->read(1) == std::byte{0});
        pending.emplace(std::move(*buffer));
        assert(buffer->read(1).error().kind == c::Errc::expired);
    }
    assert(pending->read(0).error().kind == c::Errc::expired);
    pending.reset();
    assert(budget.live == 0);
}

void memory() {
    int a[100]{}, b[99]{};
    auto last = *Index::make(99);
    // Raw object representations do not carry a proof of the invariant.
    assert(!c::at(std::span(a),std::bit_cast<Index>(101)));
    assert(!c::at(std::span(a),std::bit_cast<cx::Bounded<int,1,10>>(0)));
    assert(c::at(std::span(a),last) && !c::at(std::span(b),last));
    assert(!c::at(std::span<int>(b),last));
    assert(c::slice(std::span(a), 0, 100)->size() == 100);
    assert(!c::slice(std::span(a), 1, SIZE_MAX));
    assert(!c::slice(std::span(a), SIZE_MAX, 1));
    assert(c::slice(std::span(a),100,0) && !c::slice(std::span(a),100,1));
    c::StaticVector<std::unique_ptr<int>,1> v;
    assert(v.emplace(std::make_unique<int>(3)) && !v.emplace(nullptr));
    assert(*v.get(0)->front() == 3);
    v.clear();
    assert(!v.get(0));
    c::StaticVector<int,2> slots;
    assert(slots.emplace(7));
    auto first = slots.get(0);
    assert(first && slots.emplace(9) && first->data() == slots.get(0)->data());
    assert(first->front() == 7 && slots.get(1)->front() == 9);
    // The original span is invalid from here on. Always reacquire it.
    slots.clear();
    assert(!slots.get(0) && slots.emplace(42) && slots.get(0)->front() == 42);
    struct Throws {
        explicit Throws(bool fail) { if (fail) throw 1; }
    };
    c::StaticVector<Throws,1> partial;
    try { (void)partial.emplace(true); }
    catch (int) {}
    assert(partial.size() == 0 && !partial.get(0) && partial.emplace(false));
    std::array<std::byte,2048> storage{};
    std::pmr::monotonic_buffer_resource pool(storage.data(),storage.size(),std::pmr::null_memory_resource());
    c::Arena<4> arena(pool);
    auto buf = arena.allocate(4);
    assert(buf && !arena.allocate(1) && buf->write(3,std::byte{42}));
    assert(buf->read(3) == std::byte{42} && !buf->read(4));
    arena.reset();
    assert(buf->read(0).error().kind == c::Errc::expired);
    bool exhausted = false;
    try { c::Arena<4> no_space(*std::pmr::null_memory_resource()); }
    catch (const std::bad_alloc&) { exhausted = true; }
    assert(exhausted);
}
void files(const c::Path& root) {
    auto src = root/u8"数据 file", dst = root/"out";
    auto lazy = cx::file(src);
    assert(!lazy.open());
    assert(cx::write(src,"") && lazy.text()->empty());
    assert(cx::write(src,"abc") && lazy.text() == "abc");
    assert(!cx::write(src,lazy) && !cx::write(src,"fail",{.mode=c::Mode::create_new}));
    assert(cx::write(src,"xyz",{.mode=c::Mode::append}) && lazy.text() == "abcxyz");
    assert(!lazy.bytes({.bytes=5}));
    assert(!cx::file(c::Path(std::string("a\0b",3))).open());
    for (std::string bad : {"\xc0\xaf","\xed\xa0\x80","\xf4\x90\x80\x80","\xe2\x82"}) {
        assert(!cx::write(src,bad));
        assert(cx::write(src,std::as_bytes(std::span(bad))));
        assert(!lazy.text());
    }
    std::string bulk(1100000, 'a');
    bulk += "\xf0\x9f\x98\x80";
    assert(cx::write(src,bulk));
    for (bool fast : {true,false}) {
        auto saved = cx::write(dst,lazy,{.fast=fast});
        assert(saved && saved->bytes == bulk.size() && cx::file(dst).text() == bulk);
        if (!fast) assert(!saved->accelerated);
        std::cout << "accelerated=" << saved->accelerated << '\n';
    }
    auto in = lazy.open();
    auto same = c::Output::open(src,true);
    assert(same && in && !c::transfer(*in,*same));
    assert(std::move(*same).finish());
    auto target = c::Output::open(root/"move");
    assert(target);
    auto moved = std::move(*target);
    assert(!target->write({}) && std::move(moved).finish() && !std::move(moved).finish());
    c::async::Channel<int> closed(1);
    std::jthread receiver([&] {
        auto n = closed.receive();
        assert(!n && n.error().kind == c::Errc::closed);
    });
    closed.close();
    receiver.join();
    std::stop_source cancelled;
    cancelled.request_stop();
    assert(!cx::write(dst,"bad",{.control={.stop=cancelled.get_token()}}));
    assert(!cx::write(dst,lazy,{.control={.deadline=std::chrono::steady_clock::now()}}));
    assert(cx::file(dst).text() == bulk);
    // A failed input must not replace the existing destination.
    auto drained = std::move(*in).bytes();
    assert(drained && !cx::write(dst,std::move(*in)) && cx::file(dst).text() == bulk);
#ifdef __linux__
    if (std::filesystem::exists("/dev/full")) {
        auto full = c::Output::open("/dev/full",true);
        auto input = lazy.open();
        assert(full && input);
        auto failure = c::transfer(*input,*full,{},false);
        assert(!failure && failure.error().confirmed == 0 && failure.error().cause.native == ENOSPC);
    }
#endif
}
void concurrency(const c::Path& root) {
    c::async::Channel<int> q(1);
    assert(q.send(7));
    auto timeout = q.send(8,{.deadline=std::chrono::steady_clock::now()});
    assert(!timeout && timeout.error().kind == c::Errc::timeout);
    std::atomic<bool> exited = false;
    {
        c::async::TaskGroup group(1);
        assert(group.start([&](std::stop_token stop) {
            auto result = q.send(8,{.stop=stop});
            assert(!result && result.error().kind == c::Errc::cancelled);
            exited = true;
        }));
        assert(!group.start([](auto){}));
    }
    assert(exited);
    q.close();
    assert(q.receive() == 7 && !q.receive() && !q.send(9));
    c::async::Executor ex;
    auto w = c::async::write(ex,root/"async",c::Bytes{std::byte{1}});
    assert(std::move(w).wait()->bytes == 1);
    auto r = cx::file(root/"async").open();
    auto copy = c::async::write(ex,root/"async2",std::move(*r));
    assert(ex.join() && std::move(copy).wait()->bytes == 1);
    c::async::TaskGroup failing;
    assert(failing.start([](auto){throw 1;}));
    assert(!failing.join());
}
int main() {
    arithmetic<signed char>();
    arithmetic<unsigned char>();
    memory();
    generations();
    files(".");
    concurrency(".");
}
