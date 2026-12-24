// SPDX-License-Identifier: Apache-2.0
#include <cx/fs/atomic_stream.hpp>

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

using cx::Bytes;
using cx::MutableBytes;
using cx::Result;
using cx::fs::AtomicStreamFailure;
using cx::fs::Path;

// A test-owned root whose lifetime encloses all paths and streams used below.
class TestRoot {
    std::filesystem::path native_;

  public:
    TestRoot() {
        static std::uint64_t sequence = 0;
        const auto base = std::filesystem::temp_directory_path();
        for (;;) {
            native_ = base / ("cx-atomic-stream-test-" +
                              std::to_string(++sequence));
            std::error_code ec;
            if (std::filesystem::create_directory(native_, ec))
                break;
            assert(ec == std::errc::file_exists);
        }
    }

    TestRoot(const TestRoot &) = delete;
    TestRoot &operator=(const TestRoot &) = delete;

    ~TestRoot() {
        std::error_code ec;
        std::filesystem::remove_all(native_, ec);
    }

    [[nodiscard]] Path path(std::string_view leaf) const {
        auto name = Path::from_utf8(leaf);
        assert(name);
        auto joined = root_path().join(*name);
        assert(joined);
        return std::move(*joined);
    }

    [[nodiscard]] Path root_path() const {
        auto result = Path::native(native_);
        assert(result);
        return std::move(*result);
    }
};

// Small bounded source. It deliberately returns chunks smaller than scratch to
// exercise repeated transfer calls and reports EOF together with the last data.
struct ChunkReader {
    using error_type = int;
    std::string_view input;
    std::size_t offset = 0;
    std::size_t chunk = 3;
    bool fail_after_prefix = false;

    [[nodiscard]] Result<cx::io::Read, int> read_some(MutableBytes dst) {
        if (fail_after_prefix && offset >= 4)
            return std::unexpected(73);
        if (offset == input.size())
            return cx::io::Read{0, true};
        const std::size_t n = std::min({dst.size(), chunk, input.size() - offset});
        for (std::size_t i = 0; i < n; ++i)
            dst[i] = static_cast<std::byte>(input[offset + i]);
        offset += n;
        return cx::io::Read{n, offset == input.size()};
    }
};

[[nodiscard]] std::string read_file(const Path &path) {
    std::error_code ec;
    std::string content;
    std::filesystem::path native = path.native();
    const auto size = std::filesystem::file_size(native, ec);
    assert(!ec);
    content.resize(static_cast<std::size_t>(size));
    if (!content.empty()) {
        FILE *file = std::fopen(native.string().c_str(), "rb");
        assert(file != nullptr);
        const std::size_t count = std::fread(content.data(), 1, content.size(), file);
        assert(count == content.size());
        assert(std::fclose(file) == 0);
    }
    return content;
}

[[nodiscard]] bool exists(const Path &path) {
    std::error_code ec;
    const bool result = std::filesystem::exists(path.native(), ec);
    assert(!ec);
    return result;
}

void writes_chunks_and_commits() {
    TestRoot root;
    const Path target = root.path("chunked.bin");
    constexpr std::string_view old = "previous value";
    constexpr std::string_view payload = "streamed in several small pieces";
    auto old_bytes = std::as_bytes(std::span(old.data(), old.size()));
    auto seeded = cx::fs::write_atomic(target, old_bytes);
    assert(seeded && seeded->committed());

    ChunkReader reader{payload, 0, 2};
    std::array<std::byte, 5> scratch{};
    auto result = cx::fs::write_atomic_from(target, reader, MutableBytes(scratch));
    assert(result);
    assert(result->committed);
    assert(result->consumed == payload.size());
    assert(result->accepted == payload.size());
    assert(result->completion == cx::io::TransferCompletion::complete);
    assert(read_file(target) == payload);
}

void reader_failure_preserves_previous_file() {
    TestRoot root;
    const Path target = root.path("preserved.bin");
    constexpr std::string_view old = "keep this exact content";
    auto old_bytes = std::as_bytes(std::span(old.data(), old.size()));
    assert(cx::fs::write_atomic(target, old_bytes));

    ChunkReader reader{"new content that fails", 0, 2, true};
    std::array<std::byte, 4> scratch{};
    auto result = cx::fs::write_atomic_from(target, reader, MutableBytes(scratch));
    assert(!result);
    assert(result.error().reason == AtomicStreamFailure::reader_error);
    assert(result.error().readerCause && *result.error().readerCause == 73);
    assert(!result.error().committed);
    assert(read_file(target) == old);
}

void exact_short_source_preserves_previous_file() {
    TestRoot root;
    const Path target = root.path("short.bin");
    constexpr std::string_view old = "prior bytes";
    auto old_bytes = std::as_bytes(std::span(old.data(), old.size()));
    assert(cx::fs::write_atomic(target, old_bytes));

    ChunkReader reader{"abc", 0, 2};
    std::array<std::byte, 4> scratch{};
    cx::io::TransferOptions options{};
    options.exact = 5;
    auto result = cx::fs::write_atomic_from(target, reader, MutableBytes(scratch), options);
    assert(!result);
    assert(result.error().reason == AtomicStreamFailure::end_of_stream);
    assert(result.error().transferFailure == cx::io::CopyFailure::end_of_stream);
    assert(result.error().consumed == 3);
    assert(result.error().accepted == 3);
    assert(read_file(target) == old);
}

void empty_stream_and_zero_limit_commit_empty_file() {
    TestRoot root;
    const Path target = root.path("empty.bin");
    constexpr std::string_view old = "nonempty before replacement";
    auto old_bytes = std::as_bytes(std::span(old.data(), old.size()));
    assert(cx::fs::write_atomic(target, old_bytes));

    ChunkReader reader{"", 0, 1};
    MutableBytes no_scratch{};
    cx::io::TransferOptions options{};
    options.limit = 0;
    auto result = cx::fs::write_atomic_from(target, reader, no_scratch, options);
    assert(result);
    assert(result->committed);
    assert(result->consumed == 0);
    assert(result->accepted == 0);
    assert(read_file(target).empty());
}

void output_limit_commits_only_bounded_prefix() {
    TestRoot root;
    const Path target = root.path("limited.bin");
    constexpr std::string_view payload = "only the first five bytes are allowed";
    ChunkReader reader{payload, 0, 2};
    std::array<std::byte, 3> scratch{};
    cx::io::TransferOptions options{};
    options.limit = 5;
    auto result = cx::fs::write_atomic_from(target, reader, MutableBytes(scratch), options);
    assert(result);
    assert(result->committed);
    assert(result->consumed == 5);
    assert(result->accepted == 5);
    assert(read_file(target) == payload.substr(0, 5));
}

} // namespace

int main() {
    writes_chunks_and_commits();
    reader_failure_preserves_previous_file();
    exact_short_source_preserves_previous_file();
    empty_stream_and_zero_limit_commit_empty_file();
    output_limit_commits_only_bounded_prefix();
}
