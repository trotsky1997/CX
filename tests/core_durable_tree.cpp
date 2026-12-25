// SPDX-License-Identifier: Apache-2.0
#include <cx/fs/durable.hpp>
#include <cx/fs/temporary.hpp>
#include <cx/fs/tree.hpp>

#include <array>
#include <cassert>
#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace {

using cx::Path;
using namespace cx::fs;

Path checked_path(const std::filesystem::path &native) {
    auto result = Path::native(native);
    assert(result);
    return std::move(*result);
}

Path child_path(const Path &parent, std::string_view name) {
    auto leaf = Path::from_utf8(name);
    assert(leaf);
    auto child = parent.join(*leaf);
    assert(child);
    return std::move(*child);
}

void write_bytes(const Path &path, std::string_view data,
                 WriteMode mode = WriteMode::create_new) {
    auto opened = open_write(path, mode);
    assert(opened);
    File output = std::move(*opened);
    const auto *first = reinterpret_cast<const std::byte *>(data.data());
    auto wrote = output.write_some(cx::Bytes{first, data.size()});
    assert(wrote && *wrote == data.size());
    assert(output.close());
}

std::string read_bytes(const Path &path) {
    auto opened = open_read(path);
    assert(opened);
    File input = std::move(*opened);
    std::array<std::byte, 256> storage{};
    auto read = input.read_some(cx::MutableBytes{storage});
    assert(read);
    std::string result(reinterpret_cast<const char *>(storage.data()), read->count);
    assert(input.close());
    return result;
}

void test_durable_file_and_directory(const Path &root) {
    const Path file = child_path(root, "durable.bin");
    write_bytes(file, "durable-data");
    auto file_sync = sync_file(file);
    assert(file_sync);

    auto directory_sync = sync_directory(root);
    // Some supported platforms explicitly report directory flush as unsupported.
    if (!directory_sync) {
        assert(directory_sync.error().operation_id() == DurableOperation::sync_directory);
        assert(directory_sync.error().unsupported());
        assert(directory_sync.error().native_code() == 0);
    }
}

void test_copy_tree_preserves_existing_destination(const Path &root) {
    const Path source = child_path(root, "source");
    const Path destination = child_path(root, "destination");
    const Path nested = child_path(source, "nested");
    const Path empty = child_path(source, "empty");
    std::error_code ec;
    assert(std::filesystem::create_directories(nested.native(), ec) && !ec);
    ec.clear();
    assert(std::filesystem::create_directory(empty.native(), ec) && !ec);
    write_bytes(child_path(source, "top.txt"), "top");
    write_bytes(child_path(nested, "deep.txt"), "deep");

    auto copied = copy_tree(source, destination);
    assert(copied);
    assert(copied->files_copied == 2);
    assert(copied->directories_created == 3);
    assert(copied->bytes_copied == 7);
    assert(read_bytes(child_path(destination, "top.txt")) == "top");
    assert(read_bytes(child_path(child_path(destination, "nested"), "deep.txt")) == "deep");
    const auto observed_path = child_path(destination, "empty");
    assert(std::filesystem::is_directory(observed_path.native()));

    auto collision = copy_tree(source, destination);
    assert(!collision);
    assert(collision.error().reason == TreeCopyFailure::destination_status);
    // A pre-existing destination and its copied data remain present after failure.
    assert(read_bytes(child_path(destination, "top.txt")) == "top");
}

void test_copy_tree_partial_failure_and_limits(const Path &root) {
    const Path source = child_path(root, "limited-source");
    const Path destination = child_path(root, "limited-destination");
    std::error_code ec;
    assert(std::filesystem::create_directory(source.native(), ec) && !ec);
    write_bytes(child_path(source, "payload.bin"), "12345");

    TreeCopyLimits limits;
    limits.max_file_bytes = 4;
    auto failed = copy_tree(source, destination, limits);
    assert(!failed);
    assert(failed.error().reason == TreeCopyFailure::file_size_limit);
    assert(failed.error().observed_size && *failed.error().observed_size == 5);
    assert(failed.error().progress.entries_copied == 0);
    // The destination root may have been created before the file limit was found;
    // the operation is non-transactional and does not promise rollback.
    assert(std::filesystem::is_directory(destination.native()));
    const auto observed_path = child_path(destination, "payload.bin");
    assert(!std::filesystem::exists(observed_path.native()));
}

void test_symlink_is_rejected_when_supported(const Path &root) {
    const Path source = child_path(root, "link-source");
    const Path destination = child_path(root, "link-destination");
    std::error_code ec;
    assert(std::filesystem::create_directory(source.native(), ec) && !ec);
    const Path target = child_path(root, "link-target.txt");
    write_bytes(target, "outside");
    const Path link = child_path(source, "link.txt");
    std::filesystem::create_symlink(target.native(), link.native(), ec);
    if (ec) {
        // Symlink creation can be unavailable due to platform or host policy.
        return;
    }

    auto copied = copy_tree(source, destination);
    assert(!copied);
    assert(copied.error().reason == TreeCopyFailure::unsupported_entry);
    const auto observed_path = child_path(destination, "link.txt");
    assert(!std::filesystem::exists(observed_path.native()));
    assert(read_bytes(target) == "outside");
}

// Removes all test contents before the TemporaryDirectory owner removes its root.
// The error_code overload keeps this cleanup path safe during stack unwinding.
struct ContentsCleanup {
    const Path &root;
    ~ContentsCleanup() {
        std::error_code ignored;
        std::filesystem::remove_all(root.native(), ignored);
    }
};

int run(const Path &temporary_parent) {
    auto owned_root = TemporaryDirectory::create(temporary_parent, "cx-durable-tree-test");
    assert(owned_root);
    const Path root = owned_root->path();
    ContentsCleanup cleanup{root};

    test_durable_file_and_directory(root);
    test_copy_tree_preserves_existing_destination(root);
    test_copy_tree_partial_failure_and_limits(root);
    test_symlink_is_rejected_when_supported(root);

    std::error_code ec;
    for(const auto& child:std::filesystem::directory_iterator(root.native())) {
        std::filesystem::remove_all(child.path(), ec);assert(!ec);
    }
    assert(!ec);
    auto removed = owned_root->remove();
    assert(removed);
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    assert(argc <= 2);
    std::filesystem::path native_parent;
    if (argc == 2) {
        native_parent = std::filesystem::path(argv[1]);
    } else {
        std::error_code ec;
        native_parent = std::filesystem::temp_directory_path(ec);
        assert(!ec);
    }
    const Path temporary_parent = checked_path(native_parent);
    assert(std::filesystem::is_directory(temporary_parent.native()));
    return run(temporary_parent);
}
