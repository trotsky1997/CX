// SPDX-License-Identifier: Apache-2.0
#include "catalog_gzip_writer.hpp"
#include "cx.hpp"

#include <archive.h>
#include <archive_entry.h>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <limits>
#include <memory>
#include <new>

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

struct WriteDeleter {
    void operator()(struct archive *handle) const noexcept {
        if (handle) {
            CX_UNSAFE_FFI {
                archive_write_free(handle);
            }
        }
    }
};

struct EntryDeleter {
    void operator()(struct archive_entry *entry) const noexcept {
        if (entry) {
            CX_UNSAFE_FFI {
                archive_entry_free(entry);
            }
        }
    }
};

struct Sink {
    std::string bytes;
    std::size_t limit;
    bool exceeded = false;
    std::exception_ptr exception;
};

// Exceptions must never unwind through libarchive's C callbacks.
la_ssize_t write_chunk(struct archive *, void *opaque, const void *data,
                       std::size_t size) noexcept {
    auto &sink = *static_cast<Sink *>(opaque);
    if (sink.exceeded || sink.exception) return -1;
    if (size > sink.limit - sink.bytes.size() ||
        static_cast<std::uintmax_t>(size) >
            static_cast<std::uintmax_t>((std::numeric_limits<la_ssize_t>::max)())) {
        sink.exceeded = true;
        return -1;
    }
    try {
        if (size != 0) sink.bytes.append(static_cast<const char *>(data), size);
        return static_cast<la_ssize_t>(size);
    } catch (...) {
        sink.exception = std::current_exception();
        return -1;
    }
}

void check_sink(const Sink &sink) {
    if (sink.exception) std::rethrow_exception(sink.exception);
    if (sink.exceeded) fail_gzip("gzip catalog shard exceeds compressed size limit");
}

void check_status(int status, const Sink &sink, const char *message) {
    check_sink(sink);
    if (status != ARCHIVE_OK) fail_gzip(message);
}

} // namespace

std::string encode_catalog_gzip(std::string_view input, std::size_t max_expanded,
                                std::size_t max_compressed) {
    if (input.empty()) fail_gzip("empty catalog shard");
    if (input.size() > max_expanded)
        fail_gzip("catalog shard exceeds expanded size limit");
    if (static_cast<std::uintmax_t>(input.size()) >
        static_cast<std::uintmax_t>((std::numeric_limits<la_int64_t>::max)()))
        fail_gzip("catalog shard exceeds archive entry size limit");

    // The sink outlives the archive, including cleanup on exceptional exits.
    Sink sink{{}, max_compressed, false, {}};
    struct archive *raw = nullptr;
    CX_UNSAFE_FFI {
        raw = archive_write_new();
    }
    if (!raw) throw std::bad_alloc();
    std::unique_ptr<struct archive, WriteDeleter> handle(raw);
    int rc = ARCHIVE_FATAL;
    CX_UNSAFE_FFI {
        rc = archive_write_set_format_raw(handle.get());
    }
    check_status(rc, sink, "raw archive format unavailable");
    CX_UNSAFE_FFI {
        rc = archive_write_add_filter_gzip(handle.get());
    }
    check_status(rc, sink, "gzip catalog compression capability unavailable");
    // Disable block padding so the result contains only the gzip stream.
    CX_UNSAFE_FFI {
        rc = archive_write_set_bytes_per_block(handle.get(), 0);
    }
    check_status(rc, sink, "failed to configure gzip catalog output");
    CX_UNSAFE_FFI {
        rc = archive_write_open(handle.get(), &sink, nullptr, write_chunk, nullptr);
    }
    check_status(rc, sink, "failed to open gzip catalog output");

    struct archive_entry *raw_entry = nullptr;
    CX_UNSAFE_FFI {
        raw_entry = archive_entry_new();
    }
    if (!raw_entry) throw std::bad_alloc();
    std::unique_ptr<struct archive_entry, EntryDeleter> entry(raw_entry);
    CX_UNSAFE_FFI {
        archive_entry_set_pathname(entry.get(), "catalog.jsonl");
        archive_entry_set_filetype(entry.get(), AE_IFREG);
        archive_entry_set_perm(entry.get(), 0644);
        archive_entry_set_size(entry.get(), static_cast<la_int64_t>(input.size()));
        rc = archive_write_header(handle.get(), entry.get());
    }
    check_status(rc, sink, "failed to write gzip catalog header");

    std::size_t offset = 0;
    while (offset < input.size()) {
        const std::size_t count = (std::min)(input.size() - offset, std::size_t{65536});
        la_ssize_t written = -1;
        CX_UNSAFE_FFI {
            written = archive_write_data(handle.get(), input.data() + offset, count);
        }
        check_sink(sink);
        if (written <= 0 || static_cast<std::uintmax_t>(written) > count)
            fail_gzip("failed to write gzip catalog bytes");
        offset += static_cast<std::size_t>(written);
    }
    CX_UNSAFE_FFI {
        rc = archive_write_finish_entry(handle.get());
    }
    check_status(rc, sink, "failed to finish gzip catalog entry");
    CX_UNSAFE_FFI {
        rc = archive_write_close(handle.get());
    }
    check_status(rc, sink, "failed to finalize gzip catalog stream");
    return std::move(sink.bytes);
}

} // namespace cx::upstream_native

#undef CX_UNSAFE_FFI
