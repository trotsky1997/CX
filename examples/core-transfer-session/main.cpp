#include <cx/core/transfer_session.hpp>

#include <algorithm>
#include <cstddef>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>

struct MemoryReader {
    std::string_view data;
    std::size_t offset = 0;
    cx::Result<cx::io::Read, int> read_some(cx::MutableBytes out) {
        const auto count = std::min(out.size(), data.size() - offset);
        for (std::size_t i = 0; i < count; ++i)
            out[i] = static_cast<std::byte>(static_cast<unsigned char>(data[offset + i]));
        offset += count;
        return cx::io::Read{count, offset == data.size()};
    }
};

struct LocalSink {
    std::string data;
    bool writable = false;
    cx::Result<std::size_t, int> write_some(cx::Bytes input) {
        if (!writable) return std::unexpected(1);
        const auto count = std::min<std::size_t>(3, input.size());
        for (auto b : input.first(count)) data.push_back(static_cast<char>(std::to_integer<unsigned char>(b)));
        return count;
    }
};

int main() {
    MemoryReader source{"A short memory source."};
    LocalSink sink;
    cx::io::TransferSession session(source, sink, 8);
    auto first = session.pump();
    if (!first) {
        sink.writable = true;
        auto resumed = session.pump();
        (void)resumed;
    }
    std::cout << sink.data << '\n';
}
