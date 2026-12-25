#include <cx/fs/region.hpp>
#include <cx/fs/temporary.hpp>

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>
#include <utility>

namespace {

void write_bytes(cx::fs::File &file, std::string_view text) {
    const auto bytes = cx::Bytes{reinterpret_cast<const std::byte *>(text.data()), text.size()};
    auto written = file.write_some(bytes);
    assert(written && *written == text.size());
    assert(file.flush());
}

void test_file_region() {
    auto parent = cx::Path::native(std::filesystem::temp_directory_path());
    assert(parent);
    auto temporary = cx::fs::TemporaryFile::create(*parent, "cx-region-test");
    assert(temporary);

    constexpr std::string_view contents = "0123456789";
    write_bytes(temporary->file(), contents);
    assert(temporary->file().close());

    // A region owns the file handle moved into it and reads only its bounded range.
    auto opened = cx::fs::open_read(temporary->path());
    assert(opened);
    auto made = cx::fs::region(std::move(*opened), 3, 4);
    assert(made);
    assert(!opened->is_open());
    cx::fs::FileRegion view = std::move(*made);
    assert(view.length() == 4);
    assert(view.position() == 0);
    assert(view.remaining() == 4);

    std::array<std::byte, 8> buffer{};
    auto first = view.read_some(cx::MutableBytes{buffer});
    assert(first && first->count == 4 && first->eof);
    assert(view.position() == 4 && view.remaining() == 0);
    assert(static_cast<char>(buffer[0]) == '3');
    assert(static_cast<char>(buffer[1]) == '4');
    assert(static_cast<char>(buffer[2]) == '5');
    assert(static_cast<char>(buffer[3]) == '6');
    auto at_end = view.read_some(cx::MutableBytes{buffer});
    assert(at_end && at_end->count == 0 && at_end->eof);
    assert(view.close());
    auto closed_at_end = view.read_some(cx::MutableBytes{buffer});
    assert(!closed_at_end && closed_at_end.error().file_error() &&
           closed_at_end.error().file_error()->kind() == cx::fs::FileErrorCode::closed);
    auto closed_empty_read = view.read_some(cx::MutableBytes{});
    assert(!closed_empty_read && closed_empty_read.error().file_error() &&
           closed_empty_read.error().file_error()->kind() == cx::fs::FileErrorCode::closed);

    auto empty_file = cx::fs::open_read(temporary->path());
    assert(empty_file);
    auto empty_result = cx::fs::region(std::move(*empty_file), 10, 0);
    assert(empty_result);
    auto empty = std::move(*empty_result);
    assert(empty.length() == 0 && empty.remaining() == 0);
    auto empty_read = empty.read_some(cx::MutableBytes{buffer});
    assert(empty_read && empty_read->count == 0 && empty_read->eof);
    auto zero_noop = empty.read_some(cx::MutableBytes{});
    assert(zero_noop && zero_noop->count == 0 && !zero_noop->eof);
    assert(empty.close());
    auto zero_closed = empty.read_some(cx::MutableBytes{buffer});
    assert(!zero_closed && zero_closed.error().file_error() &&
           zero_closed.error().file_error()->kind() == cx::fs::FileErrorCode::closed);

    // Empty destinations do not consume bytes or report the region boundary.
    auto short_file = cx::fs::open_read(temporary->path());
    assert(short_file);
    auto short_result = cx::fs::region(std::move(*short_file), 1, 2);
    assert(short_result);
    auto short_region = std::move(*short_result);
    auto no_op = short_region.read_some(cx::MutableBytes{});
    assert(no_op && no_op->count == 0 && !no_op->eof);
    assert(short_region.position() == 0);
    std::array<std::byte, 1> one{};
    auto one_read = short_region.read_some(cx::MutableBytes{one});
    assert(one_read && one_read->count == 1 && !one_read->eof);
    assert(static_cast<char>(one[0]) == '1');
    auto two_read = short_region.read_some(cx::MutableBytes{one});
    assert(two_read && two_read->count == 1 && two_read->eof);
    assert(static_cast<char>(one[0]) == '2');

    auto moved = std::move(short_region);
    assert(moved.length() == 2 && moved.position() == 2 && moved.remaining() == 0);
    auto moved_from_read = short_region.read_some(cx::MutableBytes{one});
    assert(!moved_from_read && moved_from_read.error().file_error() &&
           moved_from_read.error().file_error()->kind() == cx::fs::FileErrorCode::closed);
    auto moved_eof = moved.read_some(cx::MutableBytes{one});
    assert(moved_eof && moved_eof->count == 0 && moved_eof->eof);
    auto closed = moved.close();
    assert(closed);
    auto closed_read = moved.read_some(cx::MutableBytes{one});
    assert(!closed_read);
    assert(closed_read.error().kind() == cx::fs::RegionErrorCode::file_error);
    assert(closed_read.error().file_error());
    assert(closed_read.error().file_error()->kind() == cx::fs::FileErrorCode::closed);

    // The range is live, not a snapshot. A short underlying file confirms
    // only the available prefix; a later append can complete the remainder.
    auto prefix_file = cx::fs::open_read(temporary->path());
    assert(prefix_file);
    auto prefix_result = cx::fs::region(std::move(*prefix_file), 8, 4);
    assert(prefix_result);
    auto live = std::move(*prefix_result);
    std::array<std::byte, 4> tail{std::byte{'?'}, std::byte{'?'}, std::byte{'?'}, std::byte{'?'}};
    auto partial = live.read_some(cx::MutableBytes{tail});
    assert(!partial && partial.error().kind() == cx::fs::RegionErrorCode::early_eof);
    assert(partial.error().confirmed_bytes() == 2);
    assert(live.position() == 2 && live.remaining() == 2);
    assert(tail[0] == std::byte{'8'} && tail[1] == std::byte{'9'});
    assert(tail[2] == std::byte{'?'} && tail[3] == std::byte{'?'});
    auto no_more = live.read_some(cx::MutableBytes{tail}.subspan(2));
    assert(!no_more && no_more.error().kind() == cx::fs::RegionErrorCode::early_eof);
    assert(no_more.error().confirmed_bytes() == 0 && live.position() == 2);
    auto append = cx::fs::open_write(temporary->path(), cx::fs::WriteMode::append);
    assert(append);
    write_bytes(*append, "ab");
    assert(append->close());
    auto recovered = live.read_some(cx::MutableBytes{tail}.subspan(2));
    assert(recovered && recovered->count == 2 && recovered->eof);
    assert(live.position() == 4 && live.remaining() == 0);
    assert((tail == std::array{std::byte{'8'}, std::byte{'9'}, std::byte{'a'}, std::byte{'b'}}));
    assert(live.close());

    auto closed_file = cx::fs::File{};
    auto closed_region = cx::fs::region(std::move(closed_file), 0, 0);
    assert(!closed_region);
    assert(closed_region.error().kind() == cx::fs::RegionErrorCode::closed);

    auto overflow_file = cx::fs::open_read(temporary->path());
    assert(overflow_file);
    auto overflow = cx::fs::region(std::move(*overflow_file),
                                   std::numeric_limits<std::uint64_t>::max(), 1);
    assert(!overflow);
    assert(overflow.error().kind() == cx::fs::RegionErrorCode::overflow);
}

} // namespace

int main() {
    test_file_region();
}
