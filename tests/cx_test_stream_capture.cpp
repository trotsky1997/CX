// SPDX-License-Identifier: Apache-2.0
#include <cx/test/capture_streams.hpp>

#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using cx::test::StreamCapture;

void expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct OriginalBuffers {
    std::streambuf* out = std::cout.rdbuf();
    std::streambuf* err = std::cerr.rdbuf();
    std::streambuf* log = std::clog.rdbuf();

    bool restored() const {
        return std::cout.rdbuf() == out && std::cerr.rdbuf() == err && std::clog.rdbuf() == log;
    }
};

void bounded_bytes() {
    OriginalBuffers original;
    StreamCapture capture(4, 3);
    const char bytes[] = {'a', '\0', 'b', static_cast<char>(0xff), 'x'};
    std::cout.write(bytes, 5);
    std::cout.put('y');
    std::cerr.write("ab", 2);
    std::clog.write("\0z", 2);
    std::cerr.flush();
    expect(std::cout.good() && std::cerr.good() && std::clog.good(), "limits must not fail streams");
    const auto result = capture.finish();
    expect(original.restored(), "finish restores all buffers");
    expect(result.stdout_bytes == std::string(bytes, 4), "stdout preserves bounded binary bytes");
    expect(result.stderr_bytes == std::string("ab\0", 3), "cerr and clog share bounded stderr");
    expect(result.stdout_truncated && result.stderr_truncated, "both limits report truncation");
    bool rejected = false;
    try { (void)capture.finish(); } catch (const std::logic_error&) { rejected = true; }
    expect(rejected, "finish cannot transfer twice");
}

void separate_outputs_and_boundaries() {
    StreamCapture capture(3, 0);
    std::cout.write("one", 3);
    std::cerr.put('!');
    const auto result = capture.finish();
    expect(result.stdout_bytes == "one" && !result.stdout_truncated, "exact limit is not truncated");
    expect(result.stderr_bytes.empty() && result.stderr_truncated, "zero limit discards output");
    StreamCapture empty(0, 0);
    const auto empty_result = empty.finish();
    expect(!empty_result.stdout_truncated && !empty_result.stderr_truncated, "empty capture is not truncated");
}

void nested_capture() {
    OriginalBuffers original;
    StreamCapture outer(20, 20);
    std::cout << "before";
    bool rejected = false;
    try { StreamCapture inner; } catch (const std::logic_error&) { rejected = true; }
    expect(rejected, "nested capture must be rejected");
    std::cout << "after";
    std::clog << "log";
    const auto result = outer.finish();
    expect(result.stdout_bytes == "beforeafter" && result.stderr_bytes == "log", "outer capture survives rejection");
    expect(original.restored(), "outer restores original streams");
    StreamCapture next;
    (void)next.finish();
}

void preserves_stream_error_state() {
    std::cout.setstate(std::ios::failbit);
    std::cerr.setstate(std::ios::eofbit);
    const auto out = std::cout.rdstate(), err = std::cerr.rdstate(), log = std::clog.rdstate();
    {
        StreamCapture capture;
        std::cout << "fresh";
        std::clog.setstate(std::ios::badbit);
        const auto result = capture.finish();
        expect(result.stdout_bytes == "fresh", "capture starts with fresh buffers");
    }
    const bool restored = std::cout.rdstate() == out && std::cerr.rdstate() == err && std::clog.rdstate() == log;
    std::cout.clear(); std::cerr.clear(); std::clog.clear();
    expect(restored, "capture must preserve the caller's error state, not leak the case's");
}

void retained_result_ownership() {
    const auto retained = [] {
        StreamCapture first(3, 3);
        std::cout.write("a\0bc", 4);
        std::clog.write("old", 3);
        return first.finish();
    }();
    {
        StreamCapture next(4, 4);
        std::cout << "new";
        std::cerr << "more!";
        const auto current = next.finish();
        expect(current.stdout_bytes == "new" && !current.stdout_truncated,
            "new capture has independent stdout");
        expect(current.stderr_bytes == "more" && current.stderr_truncated,
            "new capture has independent stderr");
    }
    expect(retained.stdout_bytes == std::string("a\0b", 3) && retained.stdout_truncated,
        "transferred stdout owns bytes after all capture objects die");
    expect(retained.stderr_bytes == "old" && !retained.stderr_truncated,
        "transferred stderr owns bytes and flags independently");
}

void exception_scope() {
    OriginalBuffers original;
    try {
        StreamCapture capture;
        std::cout << "before exception";
        throw std::runtime_error("test exception");
    } catch (const std::runtime_error&) {}
    expect(original.restored(), "unwinding restores original buffers");
    StreamCapture next;
    std::cout << "reused";
    const auto result = next.finish();
    expect(result.stdout_bytes == "reused", "ownership is released on unwinding");
}
} // namespace

int main() {
    try {
        bounded_bytes();
        separate_outputs_and_boundaries();
        nested_capture();
        exception_scope();
        retained_result_ownership();
        preserves_stream_error_state();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
