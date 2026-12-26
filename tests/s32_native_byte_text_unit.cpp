#include <cx/core/byte_buffer.hpp>
#include <cx/core/byte_text.hpp>

int main() {
    cx::ByteBuffer bytes;
    cx::ByteText text;
    if (sizeof(cx::ByteStorage) != 64 || sizeof(bytes) != 72 ||
        sizeof(text) != 72 || bytes.maximum_capacity() != 64 ||
        bytes.capacity() != 64 || text.capacity() != 64) return 1;
    if (!bytes.try_set_capacity(1)) return 2;
    int distinct = 0;
    for (int byte = 0; byte < 256; ++byte) {
        if (!bytes.try_append(static_cast<unsigned int>(byte))) return 3;
        unsigned int out = 777u;
        if (!bytes.try_read(0, out) || out != static_cast<unsigned int>(byte)) return 4;
        if (bytes.try_append(42u) || bytes.try_set(0, 256u) ||
            bytes.try_set(-1, 42u) || bytes.try_set(1, 42u)) return 5;
        int offset = 0;
        cx::ScalarResult observed = bytes.try_next(offset);
        if (!observed.has_value() || observed.value() != byte || offset != 1) return 6;
        cx::ScalarResult end = bytes.try_next(offset);
        if (end.has_value() || offset != 1 || end.error() != cx::ScalarError::out_of_range) return 7;
        if (!bytes.try_truncate(0) || observed.value() != byte) return 8;
        ++distinct;
    }
    if (distinct != 256 || bytes.try_append(256u) || bytes.try_append(4294967295u) ||
        !bytes.empty()) return 9;

    int writes = 0, reads = 0, full_refusals = 0;
    for (int cap = 0; cap <= 64; ++cap) {
        if (!bytes.try_set_capacity(cap) || bytes.try_set_capacity(-1) ||
            bytes.try_set_capacity(65) || bytes.capacity() != cap) return 10;
        for (int i = 0; i < cap; ++i) {
            if (!bytes.try_append(static_cast<unsigned int>(i + cap)) ||
                bytes.try_set_capacity(0)) return 11;
            ++writes;
        }
        if (!bytes.full() || bytes.try_append(255u) || bytes.size() != cap) return 12;
        ++full_refusals;
        for (int i = 0; i < cap; ++i) {
            unsigned int out = 777u;
            if (!bytes.try_read(i, out) || out != static_cast<unsigned int>(i + cap)) return 13;
            ++reads;
        }
        unsigned int unchanged = 777u;
        if (bytes.try_read(-1, unchanged) || bytes.try_read(cap, unchanged) ||
            unchanged != 777u || bytes.try_truncate(cap + 1) ||
            bytes.try_truncate(-1) || bytes.size() != cap) return 14;
        bytes.clear();
    }
    if (writes != 2080 || reads != 2080 || full_refusals != 65) return 15;

    // Transactional bulk and self append, preserve embedded NUL.
    if (!bytes.try_set_capacity(6) || !bytes.try_append(65u) ||
        !bytes.try_append(0u) || !bytes.try_append(255u) ||
        !bytes.try_append_bytes(bytes) || bytes.try_append_bytes(bytes) ||
        bytes.size() != 6) return 16;
    for (int i = 0; i < 6; ++i) {
        unsigned int a = 777u, b = 777u;
        if (!bytes.try_read(i, a) || !bytes.try_read(i % 3, b) || a != b) return 17;
    }
    cx::ByteBuffer small;
    if (!small.try_set_capacity(2) || !small.try_append(42u) ||
        small.try_replace(bytes) || small.size() != 1) return 18;
    cx::ScalarResult small_retained = small.try_at(0);
    if (small_retained.value_or(-1) != 42) return 18;
    if (!bytes.try_replace(small) || bytes.size() != 1 ||
        bytes.capacity() != 6 || !bytes.try_replace(bytes)) return 19;
    cx::ScalarResult replacement = bytes.try_at(0);
    if (replacement.value_or(-1) != 42) return 19;
    if (!bytes.try_append(0u) || !bytes.try_append(255u)) return 20;

    // Text copies actual bytes and explicit length, not strlen or a
    // borrowed range. Access returns owning scalar through source mutation.
    cx::ByteText owned(bytes);
    if (owned.byte_size() != 3 || owned.capacity() != 6 ||
        !bytes.try_set(0, 17u)) return 21;
    bytes.clear();
    int offset = 0;
    cx::ScalarResult first = owned.try_next(offset);
    cx::ScalarResult nul = owned.try_next(offset);
    cx::ScalarResult last = owned.try_next(offset);
    cx::ScalarResult stop = owned.try_next(offset);
    if (first.value_or(-1) != 42 || nul.value_or(-1) != 0 ||
        last.value_or(-1) != 255 || stop.has_value() || offset != 3) return 22;
    int wrong = -1;
    cx::ScalarResult bad = owned.try_next(wrong);
    if (bad.has_value() || wrong != -1 || !owned.try_append_text(owned) ||
        owned.try_append_text(owned) || owned.byte_size() != 6) return 23;
    if (!owned.try_truncate(3) || owned.try_truncate(4)) return 24;
    owned.clear();
    if (!owned.try_append_byte(7u) || first.value_or(-1) != 42 ||
        owned.byte_size() != 1) return 25;
    return first.value_or(-1);
}
