#include <cx/fs/snapshot.hpp>
#include <cx/fs/temporary.hpp>

#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <span>
#include <string_view>
#include <system_error>
#include <utility>

namespace {

class TestRoot {
    std::filesystem::path path_;

  public:
    TestRoot() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() /
                ("cx-core-file-refs-" + std::to_string(stamp));
        std::filesystem::create_directory(path_);
    }

    TestRoot(const TestRoot &) = delete;
    TestRoot &operator=(const TestRoot &) = delete;

    ~TestRoot() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }

    [[nodiscard]] cx::Path path() const {
        auto result = cx::Path::native(path_);
        assert(result);
        return std::move(*result);
    }

    [[nodiscard]] std::filesystem::path native_path(std::string_view leaf) const {
        return path_ / std::filesystem::path(std::string(leaf));
    }
};

void write_file(const cx::Path &path, std::string_view contents) {
    auto opened = cx::fs::open_write(path, cx::fs::WriteMode::create_new);
    assert(opened);
    auto &file = *opened;
    const auto data = std::as_bytes(std::span(contents.data(), contents.size()));
    auto wrote = file.write_some(data);
    assert(wrote);
    assert(*wrote == contents.size());
    auto closed = file.close();
    assert(closed);
}

cx::Path checked_path(const std::filesystem::path &native) {
    auto result = cx::Path::native(native);
    assert(result);
    return std::move(*result);
}

void assert_bytes(const cx::Buffer &actual, std::string_view expected) {
    assert(actual.size() == expected.size());
    const auto expected_bytes = std::as_bytes(std::span(expected.data(), expected.size()));
    assert(std::equal(actual.bytes().begin(), actual.bytes().end(), expected_bytes.begin(),
                      expected_bytes.end()));
}

void test_file_identity_and_rename() {
    TestRoot root;
    const auto original_native = root.native_path("identity.bin");
    const auto renamed_native = root.native_path("renamed.bin");
    write_file(checked_path(original_native), "first contents");

    auto first = cx::fs::open_read(checked_path(original_native));
    auto second = cx::fs::open_read(checked_path(original_native));
    assert(first && second);
    auto first_id = first->identity();
    auto second_id = second->identity();
    assert(first_id && second_id);
    assert(*first_id == *second_id);

    std::filesystem::rename(original_native, renamed_native);
    auto renamed = cx::fs::open_read(checked_path(renamed_native));
    assert(renamed);
    auto renamed_id = renamed->identity();
    assert(renamed_id);
    assert(*first_id == *renamed_id);

    write_file(checked_path(original_native), "replacement");
    auto replacement = cx::fs::open_read(checked_path(original_native));
    assert(replacement);
    auto replacement_id = replacement->identity();
    assert(replacement_id);
    assert(*first_id != *replacement_id);

    assert(first->close());
    assert(!first->identity());
    assert(first->identity().error().kind() == cx::fs::FileErrorCode::closed);
}

void test_file_ref_and_snapshot_ownership() {
    TestRoot root;
    const auto native = root.native_path("content.txt");
    const auto path = checked_path(native);
    write_file(path, "captured text");

    auto ref_result = cx::fs::file(path);
    assert(ref_result);
    auto ref = std::move(*ref_result);
    assert(ref.path() == path);

    auto captured = cx::fs::snapshot(ref);
    assert(captured);
    assert(captured->size() == 13);
    assert(!captured->empty());
    assert(std::equal(captured->bytes().begin(), captured->bytes().end(),
                      std::as_bytes(std::span("captured text", std::size_t{13})).begin(),
                      std::as_bytes(std::span("captured text", std::size_t{13})).end()));

    auto reader_a = captured->reader();
    auto reader_b = captured->reader();
    std::array<std::byte, 8> prefix{};
    auto read_a = reader_a.read_some(cx::MutableBytes{prefix});
    assert(read_a && read_a->count == prefix.size());
    std::array<std::byte, 8> prefix_b{};
    auto read_b = reader_b.read_some(cx::MutableBytes{prefix_b});
    assert(read_b && read_b->count == prefix_b.size());
    assert(prefix == prefix_b);

    write_file(checked_path(root.native_path("replacement.txt")), "new text");
    const auto replacement_native = root.native_path("replacement.txt");
    std::filesystem::remove(native);
    std::filesystem::rename(replacement_native, native);

    auto live_text = ref.text();
    assert(live_text);
    assert(live_text->view() == "new text");
    assert(captured->size() == 13);
    assert(std::equal(captured->bytes().begin(), captured->bytes().end(),
                      std::as_bytes(std::span("captured text", std::size_t{13})).begin(),
                      std::as_bytes(std::span("captured text", std::size_t{13})).end()));

    cx::fs::Snapshot moved(std::move(*captured));
    assert(moved.size() == 13);
    auto moved_reader = moved.reader();
    std::array<std::byte, 13> all{};
    auto moved_read = moved_reader.read_some(cx::MutableBytes{all});
    assert(moved_read && moved_read->count == all.size());
}

void test_bounded_reads_and_missing_file() {
    TestRoot root;
    const auto native = root.native_path("bounded.txt");
    write_file(checked_path(native), "abcdefghij");
    auto ref_result = cx::fs::file(checked_path(native));
    assert(ref_result);
    auto ref = std::move(*ref_result);

    cx::io::ReadOptions options{};
    options.max_bytes = 4;
    auto limited = ref.bytes(options);
    assert(!limited);
    assert(limited.error().kind() == cx::fs::ContentErrorCode::read_failed);
    assert(limited.error().operation_id() == cx::fs::ContentOperation::read_bytes);
    assert(limited.error().read_error());

    std::filesystem::remove(native);
    auto stale = ref.bytes();
    assert(!stale);
    assert(stale.error().kind() == cx::fs::ContentErrorCode::open_failed);
    assert(stale.error().operation_id() == cx::fs::ContentOperation::open_read);
    assert(stale.error().file_error());
    assert(stale.error().file_error()->kind() == cx::fs::FileErrorCode::open_failed);

    auto text_stale = ref.text();
    assert(!text_stale);
    assert(text_stale.error().kind() == cx::fs::ContentErrorCode::open_failed);
}

void test_file_move_and_close() {
    TestRoot root;
    const auto native = root.native_path("move.txt");
    write_file(checked_path(native), "move");

    auto opened = cx::fs::open_read(checked_path(native));
    assert(opened);
    cx::fs::File source = std::move(*opened);
    assert(source.is_open());
    cx::fs::File destination = std::move(source);
    assert(destination.is_open());
    assert(!source.is_open());
    assert(!source.close());
    assert(source.close().error().kind() == cx::fs::FileErrorCode::closed);
    assert(destination.close());
    assert(!destination.is_open());
    assert(!destination.close());
}

} // namespace

int main() {
    test_file_identity_and_rename();
    test_file_ref_and_snapshot_ownership();
    test_bounded_reads_and_missing_file();
    test_file_move_and_close();
}
