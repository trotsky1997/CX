// SPDX-License-Identifier: Apache-2.0
#include <cx/core/async.hpp>
#include <cassert>
#include <fstream>

namespace c = cx::core;
namespace fs = std::filesystem;

static void offsets(const c::Path& dir) {
    auto src = dir / "offsets-in";
    auto dst = dir / "offsets-out";
    std::string text(128 * 1024 + 7, 'x');
    text.replace(0, 7, "header:");
    assert(cx::write(src, text));
    for (bool fast : {false, true}) {
        auto in = cx::file(src).open();
        assert(in && in->read({}) == 0);
        std::array<std::byte, 7> prefix;
        assert(in->read(prefix) == prefix.size());
        assert(cx::write(dst, "before:"));
        auto out = c::Output::open(dst, true);
        assert(out && out->write({}) == 0);
        auto r = c::transfer(*in, *out, {}, fast);
        assert(r && r->bytes == text.size() - prefix.size());
        assert(c::transfer(*in, *out)->bytes == 0);
        assert(std::move(*out).finish());
        assert(cx::file(dst).text() == "before:" + text.substr(prefix.size()));
    }
    auto same = cx::file(src).open();
    assert(same);
    const auto before = cx::file(src).text();
    auto refused = cx::write(src, std::move(*same));
    assert(!refused && !refused.error().committed && refused.error().cause.kind == c::Errc::same_file);
    assert(cx::file(src).text() == before);
    auto bad = cx::write(dir / "moved", std::move(*same), {.mode = c::Mode::create_new});
    assert(!bad && bad.error().cause.kind == c::Errc::closed && !bad.error().committed);
    assert(!fs::exists(dir / "moved"));
#ifndef _WIN32
    auto long_name = dir / std::string(255, 'a');
    assert(cx::write(long_name, "first"));
    assert(cx::write(long_name, "second") && cx::file(long_name).text() == "second");
#endif
}

static void cancellation(const c::Path& dir) {
    std::stop_source stop;
    stop.request_stop();
    c::Control cancel{.stop = stop.get_token()};
    c::Control expired{.deadline = std::chrono::steady_clock::now()};
    auto file = dir / "keep";
    assert(cx::write(file, "old"));
    auto skipped = cx::write(file, cx::file(dir / "missing"), {.control = cancel});
    assert(!skipped && skipped.error().cause.kind == c::Errc::cancelled);
    auto timed = cx::write(file, cx::file(dir / "missing"), {.control = expired});
    assert(!timed && timed.error().cause.kind == c::Errc::timeout);
    c::async::Executor ex(1);
    auto first = c::async::write(ex, file, c::Bytes{std::byte{42}}, {.control = cancel});
    auto rejected = c::async::write(ex, dir / "busy", c::Bytes{});
    auto r = std::move(first).wait();
    assert(!r && r.error().cause.kind == c::Errc::cancelled);
    assert(std::move(rejected).wait().error().cause.kind == c::Errc::exhausted);
    assert(ex.join());
    auto closed = c::async::write(ex, dir / "closed", c::Bytes{});
    assert(std::move(closed).wait().error().cause.kind == c::Errc::closed);
    bool consumed = false;
    try { (void)std::move(first).wait(); }
    catch (const std::future_error& e) { consumed = e.code() == std::future_errc::no_state; }
    assert(consumed && cx::file(file).text() == "old");
    assert(!fs::exists(dir / "closed") && !fs::exists(dir / "busy"));
}

static void replacement(const c::Path& dir) {
    const auto path = dir / "atomic";
    // Concurrent successful replacements must never combine two producers.
    c::async::Executor ex(4);
    std::vector<c::async::Task<c::Written>> tasks;
    for (unsigned i = 1; i <= 4; ++i)
        tasks.push_back(c::async::write(ex, path, c::Bytes(1048577, static_cast<std::byte>(i))));
    assert(ex.join());
    for (auto& job : tasks) assert(std::move(job).wait()->bytes == 1048577);
    auto final = cx::file(path).bytes();
    assert(final && final->size() == 1048577);
    assert(final->front() >= std::byte{1} && final->front() <= std::byte{4});
    assert(std::all_of(final->begin(), final->end(), [&](std::byte b) { return b == final->front(); }));

    // Rename failure must remove the staged file and preserve the target.
    assert(fs::create_directory(dir / "keep-dir"));
    auto error = cx::write(dir / "keep-dir", "replace");
    assert(!error && !error.error().committed && error.error().confirmed == 7);
    assert(fs::is_directory(dir / "keep-dir"));
    for (const auto& e : fs::directory_iterator(dir))
        assert(!e.path().filename().string().starts_with(".cx-"));
}

static void channels() {
    c::async::Channel<std::unique_ptr<int>> q(1);
    auto first = std::make_unique<int>(42);
    assert(q.send(std::move(first)) && !first);
    c::async::TaskGroup team(2);
    std::atomic<bool> cancelled = false;
    assert(team.start([&](std::stop_token token) {
        auto result = q.send(std::make_unique<int>(1), {.stop = token});
        cancelled = !result && result.error().kind == c::Errc::cancelled;
    }));
    assert(team.start([](std::stop_token) { throw 42; }));
    auto failed = team.join();
    assert(!failed && failed.error().kind == c::Errc::failed && cancelled);
    q.close();
    auto result = q.receive();
    assert(result && **result == 42);
    assert(q.receive().error().kind == c::Errc::closed);
}

int main() {
    const c::Path dir("transfer-cases");
    assert(fs::create_directory(dir));
    offsets(dir);
    cancellation(dir);
    replacement(dir);
    channels();
    fs::remove_all(dir);
}
