#include <cx/fs.hpp>

static bool name(cx::LeafName& out, const char* spelling) noexcept {
    cx::ByteBuffer source;
    for (int i = 0; i < 64; ++i) {
        if (spelling[i] == 0) return out.assign(source);
        if (!source.try_append(static_cast<unsigned char>(spelling[i]))) return false;
    }
    return false;
}

static bool byte_is(const cx::ByteBuffer& bytes, int index, unsigned int value) noexcept {
    unsigned int observed = 777u;
    return bytes.try_read(index, observed) && observed == value;
}

int main() {
    cx::LeafName target, temporary, busy, link, child, missing, empty, invalid;
    if (!name(target, "target.bin") || !name(temporary, "write.tmp") ||
        !name(busy, "busy.tmp") || !name(link, "link.bin") ||
        !name(child, "child") || !name(missing, "missing.bin") ||
        !name(empty, "empty.bin")) return 1;
    if (name(invalid, ".") || name(invalid, "..") || name(invalid, "a/b") ||
        name(invalid, "-$") || invalid.valid() ||
        name(target, "../x") || !target.valid() || target.size() != 10) return 2;
    cx::ByteBuffer nul_name;
    if (!nul_name.try_append('a') || !nul_name.try_append(0u) ||
        invalid.assign(nul_name)) return 3;
    cx::ByteBuffer long_name;
    for (int i = 0; i < 64; ++i) if (!long_name.try_append('a')) return 4;
    if (invalid.assign(long_name)) return 4;

    cx::LocalDirectory opened;
    int error = 777;
    if (opened.open_current(error) != cx::FsStatus::ok || error != 0 ||
        !opened.valid() || opened.open_current(error) != cx::FsStatus::invalid_handle) return 5;
    cx::LocalDirectory directory(static_cast<cx::LocalDirectory&&>(opened));
    if (opened.valid() || !directory.valid()) return 6;
    cx::FsWork work{};
    cx::ByteBuffer out;
    if (!out.try_append(7u)) return 7;
    if (opened.read(target, out, work) != cx::FsStatus::invalid_handle || work.open_calls != 0 ||
        directory.read(invalid, out, work) != cx::FsStatus::invalid_path || work.open_calls != 0 ||
        !byte_is(out, 0, 7u)) return 8;

    if (directory.read(missing, out, work) != cx::FsStatus::not_found ||
        work.system_error != 2 || work.open_calls != 1 || out.size() != 1 ||
        !byte_is(out, 0, 7u)) return 9;
    if (directory.read(link, out, work) != cx::FsStatus::not_regular ||
        work.system_error != 40 || out.size() != 1 || !byte_is(out, 0, 7u)) return 10;
    if (directory.read(child, out, work) != cx::FsStatus::not_regular ||
        work.system_error != 22 || out.size() != 1 || !byte_is(out, 0, 7u)) return 11;

    cx::ByteBuffer first;
    if (!first.try_append(42u) || !first.try_append(0u) || !first.try_append(255u)) return 12;
    if (directory.atomic_replace(target, target, first, work) != cx::FsStatus::invalid_path ||
        work.open_calls != 0 || work.published) return 13;
    if (directory.atomic_replace(target, temporary, first, work) != cx::FsStatus::ok ||
        !work.published || !work.durable || work.bytes_written != 3 ||
        work.open_calls != 1 || work.write_calls != 1 || work.sync_calls != 2 ||
        work.close_calls != 1 || work.rename_calls != 1 || work.cleanup_calls != 0) return 14;
    if (directory.read(target, out, work) != cx::FsStatus::ok ||
        out.size() != 3 || work.bytes_read != 3 || work.read_calls != 2 ||
        work.close_calls != 1 || !byte_is(out, 0, 42u) ||
        !byte_is(out, 1, 0u) || !byte_is(out, 2, 255u)) return 15;

    // A full capacity probe reads exactly one extra byte and publishes none.
    cx::ByteBuffer small;
    if (!small.try_set_capacity(2) || !small.try_append(9u) ||
        directory.read(target, small, work) != cx::FsStatus::capacity ||
        work.bytes_read != 3 || work.read_calls != 2 || small.size() != 1 ||
        small.capacity() != 2 || !byte_is(small, 0, 9u)) return 16;

    cx::ByteBuffer replacement;
    for (int i = 0; i < 63; ++i)
        if (!replacement.try_append(static_cast<unsigned int>(i))) return 17;
    if (!replacement.try_append(255u)) return 17;

    // Preexisting temp is not ours. A symlink or nonregular target refuses
    // actual rename and releases/unlinks only the temp obtained by this call.
    if (directory.atomic_replace(target, busy, replacement, work) != cx::FsStatus::already_exists ||
        work.system_error != 17 || work.open_calls != 1 || work.write_calls != 0 ||
        work.cleanup_calls != 0 || work.published) return 18;
    if (directory.atomic_replace(link, temporary, first, work) != cx::FsStatus::not_regular ||
        work.system_error != 40 || work.rename_calls != 1 || work.cleanup_calls != 1 ||
        work.cleanup_error != 0 || work.published) return 19;
    if (directory.atomic_replace(child, temporary, first, work) != cx::FsStatus::not_regular ||
        work.system_error != 22 || work.rename_calls != 1 || work.cleanup_calls != 1 ||
        work.cleanup_error != 0 || work.published) return 20;
    if (directory.read(target, out, work) != cx::FsStatus::ok ||
        out.size() != 3 || !byte_is(out, 0, 42u)) return 21;

    if (directory.atomic_replace(target, temporary, replacement, work) != cx::FsStatus::ok ||
        work.bytes_written != 64 || !work.published || !work.durable ||
        work.write_calls != 1 || work.sync_calls != 2) return 22;
    if (directory.read(target, out, work) != cx::FsStatus::ok ||
        work.bytes_read != 64 || work.read_calls != 2 || out.size() != 64) return 23;
    int observed = 0;
    for (int i = 0; i < 63; ++i) {
        if (!byte_is(out, i, static_cast<unsigned int>(i))) return 24;
        ++observed;
    }
    if (!byte_is(out, 63, 255u) || observed != 63) return 24;

    // Zero-length publication and zero-capacity actual EOF.
    cx::ByteBuffer zero;
    if (!zero.try_set_capacity(0) ||
        directory.atomic_replace(empty, temporary, zero, work) != cx::FsStatus::ok ||
        work.bytes_written != 0 || work.write_calls != 0 ||
        !work.published || !work.durable ||
        directory.read(empty, zero, work) != cx::FsStatus::ok ||
        zero.size() != 0 || work.read_calls != 1 || work.bytes_read != 0) return 25;

    cx::LocalDirectory nested;
    if (nested.open(child, error) != cx::FsStatus::ok || error != 0 ||
        !nested.valid() || nested.read(target, small, work) != cx::FsStatus::not_found ||
        !byte_is(small, 0, 9u) || nested.close(error) != cx::FsStatus::ok ||
        nested.valid()) return 26;
    if (directory.close(error) != cx::FsStatus::ok || error != 0 ||
        directory.valid() || directory.close(error) != cx::FsStatus::ok ||
        directory.read(target, out, work) != cx::FsStatus::invalid_handle ||
        work.open_calls != 0) return 27;
    return 42;
}
