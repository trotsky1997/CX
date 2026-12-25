// SPDX-License-Identifier: Apache-2.0
#include <cx/fs/temporary.hpp>

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <span>
#include <utility>

namespace {

using cx::fs::FileErrorCode;
using cx::fs::SeekOrigin;
using ByteArray = std::array<std::byte, 6>;

constexpr ByteArray original_bytes{
    std::byte{'a'}, std::byte{'b'}, std::byte{'c'},
    std::byte{'d'}, std::byte{'e'}, std::byte{'f'}};

bool equals(std::span<const std::byte> actual, std::span<const std::byte> expected) {
    return actual.size() == expected.size() &&
           std::equal(actual.begin(), actual.end(), expected.begin());
}

} // namespace

int main() {
    auto parent = cx::Path::native(std::filesystem::temp_directory_path());
    assert(parent);
    auto temporary = cx::fs::TemporaryFile::create(*parent, "cx-random-io");
    assert(temporary);

    auto &writer = temporary->file();
    assert(writer.is_open());
    assert(writer.write_some(cx::Bytes{original_bytes.data(), original_bytes.size()}));
    assert(writer.flush());
    assert(writer.close());

    auto opened = cx::fs::open_read(temporary->path());
    assert(opened);
    auto reader = std::move(*opened);

    // Empty buffers do not probe EOF or move the sequential cursor.
    std::array<std::byte, 0> empty{};
    auto empty_read = reader.read_some(cx::MutableBytes{empty.data(), empty.size()});
    assert(empty_read && empty_read->count == 0 && !empty_read->eof);
    auto initial_position = reader.position();
    assert(initial_position && *initial_position == 0);

    // Explicit reads are bounded to the supplied buffer and preserve the cursor.
    std::array<std::byte, 3> middle{};
    auto at_middle = reader.read_at(2, cx::MutableBytes{middle.data(), middle.size()});
    constexpr std::array expected_middle{std::byte{'c'}, std::byte{'d'}, std::byte{'e'}};
    assert(at_middle && at_middle->count == middle.size());
    assert(equals(middle, expected_middle));
    auto position_after_random_read = reader.position();
    assert(position_after_random_read && *position_after_random_read == 0);

    // Reads crossing EOF return the available prefix and report EOF.
    std::array<std::byte, 4> tail{};
    auto at_tail = reader.read_at(4, cx::MutableBytes{tail.data(), tail.size()});
    constexpr std::array expected_tail{std::byte{'e'}, std::byte{'f'}};
    assert(at_tail && at_tail->count == expected_tail.size() && at_tail->eof);
    assert(equals(std::span<const std::byte>{tail.data(), at_tail->count}, expected_tail));
    auto at_eof = reader.read_at(original_bytes.size(), cx::MutableBytes{tail.data(), tail.size()});
    assert(at_eof && at_eof->count == 0 && at_eof->eof);
    auto after_eof_random_read = reader.position();
    assert(after_eof_random_read && *after_eof_random_read == 0);

    // A sequential read still begins at the original cursor after read_at calls.
    std::array<std::byte, 2> first{};
    auto sequential = reader.read_some(cx::MutableBytes{first.data(), first.size()});
    constexpr std::array expected_first{std::byte{'a'}, std::byte{'b'}};
    assert(sequential && sequential->count == first.size());
    assert(equals(first, expected_first));
    assert(reader.close());

    // Seeking and writing a bounded range changes only that range.
    auto update = cx::fs::open_write(temporary->path(), cx::fs::WriteMode::update_existing);
    assert(update);
    auto &updater = *update;
    auto write_position = updater.seek(1, SeekOrigin::begin);
    assert(write_position && *write_position == 1);
    constexpr std::array replacement{std::byte{'X'}, std::byte{'Y'}};
    auto written = updater.write_some(cx::Bytes{replacement.data(), replacement.size()});
    assert(written && *written == replacement.size());
    std::array<std::byte, 0> empty_write{};
    auto no_write = updater.write_some(cx::Bytes{empty_write.data(), empty_write.size()});
    assert(no_write && *no_write == 0);
    auto cursor_after_write = updater.position();
    assert(cursor_after_write && *cursor_after_write == 3);
    assert(updater.close());

    auto verify_open = cx::fs::open_read(temporary->path());
    assert(verify_open);
    auto verify = std::move(*verify_open);
    std::array<std::byte, 6> final_bytes{};
    auto final_read = verify.read_at(0, cx::MutableBytes{final_bytes.data(), final_bytes.size()});
    constexpr std::array expected_final{
        std::byte{'a'}, std::byte{'X'}, std::byte{'Y'},
        std::byte{'d'}, std::byte{'e'}, std::byte{'f'}};
    assert(final_read && final_read->count == expected_final.size());
    assert(equals(final_bytes, expected_final));

    // An offset outside the supported signed file-offset range is rejected.
    auto out_of_range = verify.read_at(std::numeric_limits<std::uint64_t>::max(),
                                       cx::MutableBytes{tail.data(), tail.size()});
    assert(!out_of_range);
    assert(out_of_range.error().kind() == FileErrorCode::offset_out_of_range);

    // Closed and moved-from resources reject operations with typed errors.
    assert(verify.close());
    auto closed_read = verify.read_at(0, cx::MutableBytes{tail.data(), tail.size()});
    assert(!closed_read && closed_read.error().kind() == FileErrorCode::closed);

    auto move_source_result = cx::fs::open_read(temporary->path());
    assert(move_source_result);
    auto move_source = std::move(*move_source_result);
    auto move_target = std::move(move_source);
    assert(!move_source.is_open() && move_target.is_open());
    auto moved_read = move_source.read_at(0, cx::MutableBytes{tail.data(), tail.size()});
    assert(!moved_read && moved_read.error().kind() == FileErrorCode::closed);
    assert(move_target.close());

    assert(temporary->close_and_remove());
    return 0;
}
