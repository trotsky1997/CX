// SPDX-License-Identifier: Apache-2.0
#include "cx/fs/mapped_write.hpp"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

int main() {
    namespace fs = std::filesystem;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = fs::temp_directory_path() / ("cx-mapped-write-" + std::to_string(stamp));
    {
        std::ofstream out(path, std::ios::binary);
        out << "0123456789abcdef";
    }
    {
        auto mapped = cx::fs::MappedWrite::open(path, 3, 5);
        assert(mapped && mapped->size() == 5);
        auto bytes = mapped->bytes();
        assert(static_cast<char>(bytes[0]) == '3');
        bytes[0] = std::byte{'X'};
        bytes[4] = std::byte{'Y'};
        assert(mapped->flush());
        auto moved = std::move(*mapped);
        assert(mapped->empty() && moved.size() == 5);
        assert(moved.close());
        assert(!moved.close());
        auto range = cx::fs::MappedWrite::open(path, 15, 2);
        assert(!range);
        auto missing = cx::fs::MappedWrite::open(path / "missing", 0, 1);
        assert(!missing);
    }
    {
        std::ifstream in(path, std::ios::binary);
        std::string contents((std::istreambuf_iterator<char>(in)), {});
        assert(contents == "012X5678Yabcdef");
    }
    fs::remove(path);
}
