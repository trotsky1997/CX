// SPDX-License-Identifier: Apache-2.0
#include "native_catalog_extensions.hpp"

#include <archive.h>
#include <archive_entry.h>

#include <array>
#include <cstddef>
#include <memory>
#include <new>
#include <string>
#include <string_view>

#if defined(__has_cpp_attribute)
#if __has_cpp_attribute(cx::unsafe)
#define CX_UNSAFE_FFI [[cx::unsafe("ffi")]]
#else
#define CX_UNSAFE_FFI
#endif
#else
#define CX_UNSAFE_FFI
#endif

namespace cx::upstream_native {
namespace {

[[noreturn]] void fail_gzip(const char *message) {
    cx::fail("catalog_compression", message);
}

struct ArchiveDeleter {
    void operator()(struct archive *handle) const noexcept {
        if (handle != nullptr) {
            CX_UNSAFE_FFI {
                archive_read_free(handle);
            }
        }
    }
};

using ArchivePtr = std::unique_ptr<struct archive, ArchiveDeleter>;

ArchivePtr create_archive() {
    struct archive *raw = nullptr;
    CX_UNSAFE_FFI {
        raw = archive_read_new();
    }
    if (raw == nullptr) {
        throw std::bad_alloc();
    }
    return ArchivePtr(raw);
}

int enable_raw_format(struct archive *handle) {
    int rc = ARCHIVE_FATAL;
    CX_UNSAFE_FFI {
        rc = archive_read_support_format_raw(handle);
    }
    return rc;
}

int enable_gzip_filter(struct archive *handle) {
    int rc = ARCHIVE_FATAL;
    CX_UNSAFE_FFI {
        rc = archive_read_support_filter_gzip(handle);
    }
    return rc;
}

int open_memory_archive(struct archive *handle, const void *data, std::size_t size) {
    int rc = ARCHIVE_FATAL;
    CX_UNSAFE_FFI {
        rc = archive_read_open_memory(handle, data, size);
    }
    return rc;
}

int archive_filters_count(struct archive *handle) {
    int count = 0;
    CX_UNSAFE_FFI {
        count = archive_filter_count(handle);
    }
    return count;
}

int archive_filter_at(struct archive *handle, int index) {
    int code = ARCHIVE_FILTER_NONE;
    CX_UNSAFE_FFI {
        code = archive_filter_code(handle, index);
    }
    return code;
}

int read_next_header(struct archive *handle, struct archive_entry **entry) {
    int rc = ARCHIVE_FATAL;
    CX_UNSAFE_FFI {
        rc = archive_read_next_header(handle, entry);
    }
    return rc;
}

la_ssize_t read_archive_bytes(struct archive *handle, void *dst, std::size_t count) {
    la_ssize_t n = -1;
    CX_UNSAFE_FFI {
        n = archive_read_data(handle, dst, count);
    }
    return n;
}

int close_archive(struct archive *handle) {
    int rc = ARCHIVE_FATAL;
    CX_UNSAFE_FFI {
        rc = archive_read_close(handle);
    }
    return rc;
}

void verify_gzip_filter(struct archive *handle) {
    const int count = archive_filters_count(handle);
    if (count <= 0) {
        fail_gzip("catalog shard gzip filter missing");
    }
    int gzip_count = 0;
    for (int i = 0; i < count; ++i) {
        const int code = archive_filter_at(handle, i);
        if (code == ARCHIVE_FILTER_GZIP) {
            ++gzip_count;
        } else if (code != ARCHIVE_FILTER_NONE) {
            fail_gzip("catalog shard uses unsupported compression filter");
        }
    }
    if (gzip_count != 1) {
        fail_gzip("catalog shard is not single-layer gzip");
    }
}

} // namespace

std::string decode_catalog_gzip(std::string_view compressed, std::size_t max_expanded) {
    if (compressed.empty()) {
        fail_gzip("empty gzip catalog shard");
    }

    ArchivePtr handle = create_archive();
    if (enable_raw_format(handle.get()) != ARCHIVE_OK ||
        enable_gzip_filter(handle.get()) != ARCHIVE_OK) {
        fail_gzip("gzip catalog decompression capability unavailable");
    }
    if (open_memory_archive(handle.get(), compressed.data(), compressed.size()) != ARCHIVE_OK) {
        fail_gzip("failed to open gzip catalog shard");
    }
    verify_gzip_filter(handle.get());

    struct archive_entry *entry = nullptr;
    if (read_next_header(handle.get(), &entry) != ARCHIVE_OK) {
        fail_gzip("failed to read gzip catalog shard header");
    }

    constexpr std::size_t kChunkSize = 65536;
    std::array<char, kChunkSize> chunk{};
    std::string output;
    std::size_t remaining = max_expanded;

    for (;;) {
        const std::size_t to_read =
            (remaining < chunk.size()) ? (remaining + 1u) : chunk.size();
        const la_ssize_t n = read_archive_bytes(handle.get(), chunk.data(), to_read);
        if (n < 0) {
            fail_gzip("gzip catalog shard decompression failed");
        }
        if (n == 0) {
            break;
        }
        const auto count = static_cast<std::size_t>(n);
        if (count > remaining) {
            fail_gzip("gzip catalog shard exceeds expanded size limit");
        }
        output.append(chunk.data(), count);
        remaining -= count;
    }

    if (read_next_header(handle.get(), &entry) != ARCHIVE_EOF) {
        fail_gzip("unexpected trailing entry in gzip catalog shard");
    }
    if (close_archive(handle.get()) != ARCHIVE_OK) {
        fail_gzip("failed to finalize gzip catalog shard");
    }
    return output;
}

} // namespace cx::upstream_native

#undef CX_UNSAFE_FFI
