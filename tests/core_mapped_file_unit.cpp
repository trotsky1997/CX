// SPDX-License-Identifier: Apache-2.0

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <iostream>
#include <utility>
#ifdef CX_CORE_MODULE_SIDE
import cx.fs;
#else
#include <cx/core.hpp>
#include <cx/fs.hpp>
#endif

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
    // The line decoder owns results from real mapped bytes after the
    // mapping is released. Test split across a UTF8 scalar and CRLF.
    const auto text_path = dir / ("cx-mapped-file-lines-" + std::to_string(stamp));
    { std::ofstream out(text_path, std::ios::binary); out << "a\xE2\x82\xAC\r\nb\n"; }
    cx::Utf8Lines lines(4);
    std::vector<cx::Utf8Line> owned;
    {
        auto source = cx::fs::MappedFile::open(text_path,8);
        assert(source && source->size()==8);
        auto moved=std::move(*source);
        assert(source->empty());
        auto first=lines.push(moved.bytes().first(2));
        assert(first && first->empty());
        auto second=lines.push(moved.bytes().subspan(2,3));
        assert(second && second->empty());
        auto last=lines.push(moved.bytes().subspan(5));
        assert(last && last->size()==2);
        owned=std::move(*last);
    }
    assert(fs::remove(text_path));
    assert(owned.size()==2 && owned[0].byte_offset==0 && owned[0].text=="a\xE2\x82\xAC");
    assert(owned[1].byte_offset==6 && owned[1].text=="b");
    auto end=lines.finish(); assert(end && end->empty());
    std::cout << "TRACE mapped 8 bytes released and removed, owned lines=" << owned.size()
              << " second_offset=" << owned[1].byte_offset << '\n';
    fs::remove(path);
    fs::remove(empty_path);
}
