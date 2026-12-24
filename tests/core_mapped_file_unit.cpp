// SPDX-License-Identifier: Apache-2.0
#include "cx/fs/mapped_file.hpp"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

int main() {
    namespace fs = std::filesystem;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = fs::temp_directory_path();
    const auto path = dir / ("cx-mapped-file-" + std::to_string(stamp));
    const auto empty_path = dir / ("cx-mapped-file-empty-" + std::to_string(stamp));
    {
        std::ofstream out(path, std::ios::binary);
        out << "mapped bytes";
        std::ofstream empty(empty_path, std::ios::binary);
    }
    {
        auto mapped = cx::fs::MappedFile::open(path);
        assert(mapped && mapped->size() == 12);
        const auto bytes = mapped->bytes();
        assert(bytes.size() == 12);
        assert(static_cast<char>(bytes[0]) == 'm');
        auto moved = std::move(*mapped);
        assert(mapped->empty());
        assert(moved.size() == 12);
        auto limited = cx::fs::MappedFile::open(path, 4);
        assert(!limited && limited.error() == std::make_error_code(std::errc::file_too_large));
        auto empty = cx::fs::MappedFile::open(empty_path);
        assert(empty && empty->empty() && empty->bytes().empty());
        auto missing = cx::fs::MappedFile::open(path / "missing");
        assert(!missing);
    }
    fs::remove(path);
    fs::remove(empty_path);
}
