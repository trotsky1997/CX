// SPDX-License-Identifier: Apache-2.0

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

#include <iostream>
#include <utility>
#include <iterator>
#ifdef CX_CORE_MODULE_SIDE
import cx.fs;
#else
#include <cx/fs.hpp>
#endif

template<class T> concept temporary_bytes = requires(T &&value) { std::move(value).bytes(); };
static_assert(!temporary_bytes<cx::fs::MappedWrite>);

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
        auto moved_from_flush = mapped->flush();
        assert(!moved_from_flush && moved_from_flush.error().kind() == cx::fs::FileErrorCode::closed);
        assert(moved.close());
        assert(!moved.close());
        auto closed_flush = moved.flush();
        assert(!closed_flush && closed_flush.error().kind() == cx::fs::FileErrorCode::closed);
        auto range = cx::fs::MappedWrite::open(path, 15, 2);
        assert(!range);
        auto missing = cx::fs::MappedWrite::open(path / "missing", 0, 1);
        assert(!missing);

        cx::fs::MappedWrite unopened;
        auto unopened_flush = unopened.flush();
        assert(!unopened_flush && unopened_flush.error().kind() == cx::fs::FileErrorCode::closed);
        auto zero = cx::fs::MappedWrite::open(path, 16, 0);
        assert(zero && zero->empty() && zero->bytes().empty());
        assert(zero->flush()); // Open but empty is a valid no-op.
        auto empty_owner = std::move(*zero);
        auto retired_flush = zero->flush();
        assert(!retired_flush && retired_flush.error().kind() == cx::fs::FileErrorCode::closed);
        assert(empty_owner.flush());
        assert(empty_owner.close());
        auto closed_empty = empty_owner.flush();
        assert(!closed_empty && closed_empty.error().kind() == cx::fs::FileErrorCode::closed);
        auto beyond = cx::fs::MappedWrite::open(path, 17, 0);
        assert(!beyond && beyond.error().kind() == cx::fs::FileErrorCode::offset_out_of_range);
    }
    {
        std::ifstream in(path, std::ios::binary);
        std::string contents((std::istreambuf_iterator<char>(in)), {});
        assert(contents == "012X456Y89abcdef");
    }
    const auto crossing = fs::temp_directory_path() / ("cx-mapped-write-cross-" + std::to_string(stamp));
    // Cross a standard 4KiB page and 64KiB allocation-granularity boundary
    // with an intentionally unaligned nonzero starting file offset.
    constexpr std::size_t start=65535, count=4, total=65540;
    std::string expected(total,'q');
    { std::ofstream out(crossing,std::ios::binary); out.write(expected.data(),expected.size()); }
    cx::fs::MappedWrite owner;
    {
        auto old=cx::fs::MappedWrite::open(path,0,1);
        assert(old);
        owner=std::move(*old);
        auto next=cx::fs::MappedWrite::open(crossing,start,count);
        assert(next);
        owner=std::move(*next); // release old mapping, acquire actual next region
        assert(old->empty() && next->empty() && owner.size()==count);
        auto retired=next->flush();
        assert(!retired && retired.error().kind()==cx::fs::FileErrorCode::closed);
        for (std::size_t i=0;i<count;++i) owner.bytes()[i]=std::byte('A'+i);
        assert(owner.flush());
        assert(owner.size()==count && owner.bytes()[3]==std::byte{'D'});
        expected.replace(start,count,"ABCD");
        std::ifstream before_close(crossing,std::ios::binary);
        const std::string readback((std::istreambuf_iterator<char>(before_close)),{});
        assert(readback==expected);
    }
    assert(owner.close() && owner.empty());
    auto closed=owner.flush();
    assert(!closed && closed.error().operation_id()==cx::fs::FileOperation::flush);
    { std::ifstream in(crossing,std::ios::binary);
      const std::string readback((std::istreambuf_iterator<char>(in)),{});
      assert(readback==expected && readback[start-1]=='q' && readback[start+count]=='q'); }
    assert(fs::remove(crossing));
    std::cout << "TRACE writable region offset=" << start << " size=" << count
              << " readback=ABCD neighbors=q/q closed=1 total=" << total << '\n';
    fs::remove(path);
}
