// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/model/capnp_rpc_standard_stream.hpp"
#include <cx/core/memory_stream.hpp>
#include <algorithm>
#include <array>
#include <cassert>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

namespace {
namespace rpc = cx::model::capnp::rpc::standard;

struct SplitReader {
    cx::io::SpanReader reader;
    std::size_t chunk;
    std::size_t calls = 0;
    cx::Result<cx::io::Read, cx::io::MemoryStreamError> read_some(cx::MutableBytes dst) {
        ++calls;
        return reader.read_some(dst.first(std::min(dst.size(), chunk)));
    }
};
struct SplitWriter {
    cx::io::SpanWriter writer;
    std::size_t chunk;
    cx::Result<std::size_t, cx::io::MemoryStreamError> write_some(cx::Bytes src) {
        return writer.write_some(src.first(std::min(src.size(), chunk)));
    }
};

void check_memory_stream() {
    std::array<std::byte, 4096> storage{};
    SplitWriter output{cx::io::SpanWriter{cx::MutableBytes{storage}}, 3};
    cx::io::SpanReader empty{cx::Bytes{}};
    rpc::StandardStream sender{empty, output};
    assert(sender.send(rpc::Message{rpc::Bootstrap{17}}));
    assert(sender.send(rpc::Message{rpc::Finish{17}}));
    assert(sender.send(rpc::Message{rpc::Release{42, 3}}));
    const auto bytes = cx::Bytes{storage.data(), output.writer.position()};
    for (std::size_t chunk : {std::size_t{1}, std::size_t{7}, bytes.size()}) {
        SplitReader input{cx::io::SpanReader{bytes}, chunk};
        cx::io::SpanWriter unused{cx::MutableBytes{}};
        rpc::StandardStream receiver{input, unused};
        auto first = receiver.next();
        assert(first && *first && std::get<rpc::Bootstrap>(**first).question == 17);
        const auto calls_after_first = input.calls;
        auto second = receiver.next();
        assert(second && *second && std::get<rpc::Finish>(**second).question == 17);
        if (chunk == bytes.size()) assert(input.calls == calls_after_first);
        auto third = receiver.next();
        assert(third && *third);
        const auto& release = std::get<rpc::Release>(**third);
        assert(release.id == 42 && release.reference_count == 3);
        auto end = receiver.next();
        assert(end && !*end);
        auto again = receiver.next();
        assert(again && !*again);
    }
    SplitReader truncated{cx::io::SpanReader{bytes.first(bytes.size() - 1)}, 5};
    cx::io::SpanWriter unused{cx::MutableBytes{}};
    rpc::StandardStream receiver{truncated, unused};
    assert(receiver.next());
    assert(receiver.next());
    assert(!receiver.next());
    assert(!receiver.next());
}

void check_standard_stream() {
    std::ostringstream output(std::ios::out | std::ios::binary);
    std::istringstream empty;
    rpc::StandardStream sender{empty, output};
    assert(sender.send(rpc::Message{rpc::Bootstrap{9}}));
    assert(sender.send(rpc::Message{rpc::Release{8, 2}}));
    std::istringstream input(output.str(), std::ios::in | std::ios::binary);
    input.exceptions(std::ios::failbit | std::ios::badbit);
    std::ostringstream unused;
    rpc::StandardStream receiver{input, unused};
    auto first = receiver.next();
    assert(first && *first && std::get<rpc::Bootstrap>(**first).question == 9);
    auto second = receiver.next();
    assert(second && *second && std::get<rpc::Release>(**second).reference_count == 2);
    auto end = receiver.next();
    assert(end && !*end);
}

void check_write_failure() {
    std::array<std::byte, 1> storage{};
    cx::io::SpanReader input{cx::Bytes{}};
    cx::io::SpanWriter output{cx::MutableBytes{storage}};
    rpc::StandardStream stream{input, output};
    assert(!stream.send(rpc::Message{rpc::Bootstrap{1}}));
    assert(output.position() == 1);
    assert(!stream.send(rpc::Message{rpc::Bootstrap{2}}));
}
}

int main() {
    check_memory_stream();
    check_standard_stream();
    check_write_failure();
}
