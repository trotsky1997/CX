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

    auto empty_file = cx::fs::open_read(temporary->path());
    assert(empty_file);
    auto empty_result = cx::fs::region(std::move(*empty_file), 10, 0);
    assert(empty_result);
    auto empty = std::move(*empty_result);
    assert(empty.length() == 0 && empty.remaining() == 0);
    auto empty_read = empty.read_some(cx::MutableBytes{buffer});
    assert(empty_read && empty_read->count == 0 && empty_read->eof);
    assert(empty.close());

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

    auto closed = short_region.close();
    assert(closed);
    auto closed_read = short_region.read_some(cx::MutableBytes{one});
    assert(!closed_read);
    assert(closed_read.error().kind() == cx::fs::RegionErrorCode::file_error);
    assert(closed_read.error().file_error());
    assert(closed_read.error().file_error()->kind() == cx::fs::FileErrorCode::closed);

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
