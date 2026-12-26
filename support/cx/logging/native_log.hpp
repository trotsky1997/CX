#pragma once
// SPDX-License-Identifier: Apache-2.0
#include <cx/model/bounded_json.hpp>
#include "log_storage.hpp"

namespace cx {

enum class LogLevel { trace, debug, info, warn, error };
enum class LogExposure { redacted, public_value };
enum class LogStatus {
    ok, invalid_record, invalid_name, invalid_level, invalid_exposure,
    invalid_value, duplicate_field, capacity, full, empty,
    sequence_exhausted, serialization_error
};

struct NativeLogWork {
    unsigned int emit_attempts = 0;
    unsigned int accepted = 0;
    unsigned int backpressure = 0;
    unsigned int invalid_records = 0;
    unsigned int serialization_refusals = 0;
    unsigned int sequence_refusals = 0;
    unsigned int serialized_bytes = 0;
    unsigned int stored_bytes = 0;
    unsigned int escape_sequences = 0;
    unsigned int redacted_fields = 0;
    unsigned int drained = 0;
    unsigned int output_bytes = 0;
    unsigned int drain_refusals = 0;
    unsigned int peak_pending = 0;
    bool saturated = false;
};

namespace native_log_detail {

inline void add(unsigned int& value, unsigned int amount, bool& saturated) noexcept {
    if (value > 4294967295u - amount) { value = 4294967295u; saturated = true; }
    else value += amount;
}

// Used only for fixed internal key/level/marker literals, not user C strings.
inline bool literal(ByteBuffer& out, const char* value) noexcept {
    out.clear();
    for (int i = 0; i < 64; ++i) {
        if (value[i] == 0) return true;
        if (!out.try_append(static_cast<unsigned char>(value[i]))) return false;
    }
    return false;
}

inline bool identifier(const ByteBuffer& name) noexcept {
    if (name.size() < 1 || name.size() > 32) return false;
    for (int i = 0; i < name.size(); ++i) {
        unsigned int byte = 0;
        if (!name.try_read(i, byte)) return false;
        if (!((byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
              (byte >= '0' && byte <= '9') || byte == '_' || byte == '-' || byte == '.'))
            return false;
    }
    return true;
}

inline bool level_text(LogLevel level, ByteBuffer& output) noexcept {
    switch (level) {
    case LogLevel::trace: return literal(output, "trace");
    case LogLevel::debug: return literal(output, "debug");
    case LogLevel::info: return literal(output, "info");
    case LogLevel::warn: return literal(output, "warn");
    case LogLevel::error: return literal(output, "error");
    }
    return false;
}

// Signed i32 exact decimal, including INT_MIN without signed overflow.
inline bool integer_text(int value, ByteBuffer& output) noexcept {
    output.clear();
    unsigned int magnitude = 0;
    if (value < 0) {
        magnitude = static_cast<unsigned int>(-(value + 1)) + 1u;
        if (!output.try_append('-')) return false;
    } else {
        magnitude = static_cast<unsigned int>(value);
    }
    unsigned char digits[10];
    int count = 0;
    do {
        digits[count++] = static_cast<unsigned char>('0' + magnitude % 10u);
        magnitude /= 10u;
    } while (magnitude != 0);
    while (count > 0)
        if (!output.try_append(digits[--count])) return false;
    return true;
}

inline LogStatus map(ModelStatus status) noexcept {
    if (status == ModelStatus::ok) return LogStatus::ok;
    if (status == ModelStatus::duplicate_key) return LogStatus::duplicate_field;
    if (status == ModelStatus::capacity) return LogStatus::capacity;
    if (status == ModelStatus::invalid_input || status == ModelStatus::invalid_number)
        return LogStatus::invalid_value;
    return LogStatus::invalid_record;
}

} // namespace native_log_detail

// Explicit caller-selected record only: no timestamps, host, process,
// environment, ambient context, raw C string or automatic secret discovery.
// Values default to redacted; a public value is an intentional opt-in.
class NativeLogRecord {
    ModelArena arena_;
    ModelHandle fields_;
    int field_count_ = 0;
    int redacted_ = 0;
    bool ready_ = false;
    friend class NativeLogSink;

    LogStatus preflight(const ByteBuffer& name) const noexcept {
        if (!ready_) return LogStatus::invalid_record;
        if (!native_log_detail::identifier(name)) return LogStatus::invalid_name;
        if (field_count_ == 8) return LogStatus::capacity;
        return LogStatus::ok;
    }

    LogStatus append_field(const ByteBuffer& name, ModelKind kind, bool flag,
                           const ByteBuffer& content, bool redacted) noexcept {
        const LogStatus checked = preflight(name);
        if (checked != LogStatus::ok) return checked;
        ModelHandle inserted;
        const ModelStatus status = arena_.append(fields_, true, name, kind, flag, content, inserted);
        if (status != ModelStatus::ok) return native_log_detail::map(status);
        ++field_count_;
        if (redacted) ++redacted_;
        return LogStatus::ok;
    }

public:
    NativeLogRecord() noexcept { (void)arena_.try_set_limits(12, 256, 2); }
    NativeLogRecord(const NativeLogRecord&) = delete;
    NativeLogRecord& operator=(const NativeLogRecord&) = delete;

    [[nodiscard]] bool ready() const noexcept { return ready_; }
    [[nodiscard]] int field_count() const noexcept { return field_count_; }
    [[nodiscard]] int redacted_count() const noexcept { return redacted_; }
    [[nodiscard]] int text_bytes() const noexcept { return arena_.text_bytes(); }

    // Transactional header initialization; an invalid requested event/level
    // or failed staged model commit preserves the previous accepted record.
    [[nodiscard]] LogStatus begin(LogLevel level, const ByteBuffer& event) noexcept {
        if (!native_log_detail::identifier(event)) return LogStatus::invalid_name;
        ByteBuffer level_value, key, empty;
        if (!native_log_detail::level_text(level, level_value)) return LogStatus::invalid_level;
        ModelArena staged;
        if (!staged.try_set_limits(12, 256, 2)) return LogStatus::invalid_record;
        ModelHandle root, child;
        if (staged.add_root(ModelKind::object, false, empty, root) != ModelStatus::ok ||
            !native_log_detail::literal(key, "level") ||
            staged.append(root, true, key, ModelKind::string, false, level_value, child) != ModelStatus::ok ||
            !native_log_detail::literal(key, "event") ||
            staged.append(root, true, key, ModelKind::string, false, event, child) != ModelStatus::ok ||
            !native_log_detail::literal(key, "fields") ||
            staged.append(root, true, key, ModelKind::object, false, empty, child) != ModelStatus::ok)
            return LogStatus::invalid_record;
        if (arena_.replace_from(staged) != ModelStatus::ok) return LogStatus::invalid_record;
        if (arena_.root(root) != ModelStatus::ok ||
            arena_.find(root, key, fields_) != ModelStatus::ok) {
            ready_ = false;
            return LogStatus::invalid_record;
        }
        field_count_ = 0;
        redacted_ = 0;
        ready_ = true;
        return LogStatus::ok;
    }

    [[nodiscard]] LogStatus add_redacted(const ByteBuffer& name) noexcept {
        ByteBuffer marker;
        if (!native_log_detail::literal(marker, "[REDACTED]")) return LogStatus::invalid_record;
        return append_field(name, ModelKind::string, false, marker, true);
    }

    [[nodiscard]] LogStatus add_text(const ByteBuffer& name, const ByteBuffer& value,
                                     LogExposure exposure = LogExposure::redacted) noexcept {
        // Neither value bytes, validity nor size are inspected if redacted.
        if (exposure == LogExposure::redacted) return add_redacted(name);
        if (exposure != LogExposure::public_value) return LogStatus::invalid_exposure;
        return append_field(name, ModelKind::string, false, value, false);
    }

    [[nodiscard]] LogStatus add_integer(const ByteBuffer& name, int value,
                                        LogExposure exposure = LogExposure::redacted) noexcept {
        if (exposure == LogExposure::redacted) return add_redacted(name);
        if (exposure != LogExposure::public_value) return LogStatus::invalid_exposure;
        ByteBuffer number;
        if (!native_log_detail::integer_text(value, number)) return LogStatus::invalid_value;
        return append_field(name, ModelKind::number, false, number, false);
    }

    [[nodiscard]] LogStatus add_boolean(const ByteBuffer& name, bool value,
                                        LogExposure exposure = LogExposure::redacted) noexcept {
        if (exposure == LogExposure::redacted) return add_redacted(name);
        if (exposure != LogExposure::public_value) return LogStatus::invalid_exposure;
        ByteBuffer empty;
        return append_field(name, ModelKind::boolean, value, empty, false);
    }
};

// Owning local bounded record sink, no implicit file/network/console output.
// Sequence is assigned only on a fully serialized accepted record. The
// existing real JSON serializer escapes all data, including control bytes;
// packaging adds only fixed ASCII seq-key and one line delimiter.
class NativeLogSink {
    JsonWire records_[4];
    NativeLogSlotStorage sequences_;
    int head_ = 0;
    int pending_ = 0;
    int capacity_ = 4;
    int last_sequence_ = 0;
    NativeLogWork work_{};

    void count(unsigned int& value, unsigned int amount = 1u) noexcept {
        native_log_detail::add(value, amount, work_.saturated);
    }

public:
    NativeLogSink() noexcept = default;
    NativeLogSink(const NativeLogSink&) = delete;
    NativeLogSink& operator=(const NativeLogSink&) = delete;
    [[nodiscard]] int capacity() const noexcept { return capacity_; }
    [[nodiscard]] int pending() const noexcept { return pending_; }
    [[nodiscard]] int last_sequence() const noexcept { return last_sequence_; }
    [[nodiscard]] bool try_set_capacity(int n) noexcept {
        if (pending_ != 0 || n < 0 || n > 4) return false;
        capacity_ = n;
        head_ = 0;
        return true;
    }

    void observe(NativeLogWork& output) const noexcept { output = work_; }

    [[nodiscard]] LogStatus emit(const NativeLogRecord& record) noexcept {
        count(work_.emit_attempts);
        if (pending_ == capacity_) { count(work_.backpressure); return LogStatus::full; }
        if (!record.ready_) { count(work_.invalid_records); return LogStatus::invalid_record; }
        if (last_sequence_ == 2147483647) {
            count(work_.sequence_refusals);
            return LogStatus::sequence_exhausted;
        }
        JsonWire serialized;
        JsonSerializeResult report{};
        const JsonSerializeStatus status = serialize_json(record.arena_, serialized, report);
        count(work_.serialized_bytes, static_cast<unsigned int>(report.bytes_written));
        count(work_.escape_sequences, static_cast<unsigned int>(report.escape_sequences));
        if (status != JsonSerializeStatus::ok) {
            count(work_.serialization_refusals);
            return status == JsonSerializeStatus::capacity ? LogStatus::capacity : LogStatus::serialization_error;
        }

        const int next = last_sequence_ + 1;
        ByteBuffer decimal;
        unsigned int first = 0, last = 0;
        if (!native_log_detail::integer_text(next, decimal) || serialized.size() < 2 ||
            !serialized.try_read(0, first) || !serialized.try_read(serialized.size() - 1, last) ||
            first != '{' || last != '}') {
            count(work_.serialization_refusals);
            return LogStatus::serialization_error;
        }
        // Seven fixed prefix bytes + digits + comma + existing object
        // minus its first brace + newline. Preflight before touching slot.
        if (serialized.size() + decimal.size() + 8 > JsonWire::maximum_capacity()) {
            count(work_.serialization_refusals);
            return LogStatus::capacity;
        }
        int slot = head_ + pending_;
        if (slot >= capacity_) slot -= capacity_;
        JsonWire& wire = records_[slot];
        wire.clear();
        const char* prefix = "{\"seq\":";
        for (int i = 0; prefix[i]; ++i)
            if (!wire.try_append(static_cast<unsigned char>(prefix[i]))) {
                wire.clear(); count(work_.serialization_refusals); return LogStatus::serialization_error;
            }
        for (int i = 0; i < decimal.size(); ++i) {
            unsigned int byte = 0;
            if (!decimal.try_read(i, byte) || !wire.try_append(byte)) {
                wire.clear(); count(work_.serialization_refusals); return LogStatus::serialization_error;
            }
        }
        if (!wire.try_append(',')) {
            wire.clear(); count(work_.serialization_refusals); return LogStatus::serialization_error;
        }
        for (int i = 1; i < serialized.size(); ++i) {
            unsigned int byte = 0;
            if (!serialized.try_read(i, byte) || !wire.try_append(byte)) {
                wire.clear(); count(work_.serialization_refusals); return LogStatus::serialization_error;
            }
        }
        if (!wire.try_append(10u)) {
            wire.clear(); count(work_.serialization_refusals); return LogStatus::serialization_error;
        }
        sequences_[slot] = next;
        last_sequence_ = next;
        ++pending_;
        count(work_.accepted);
        count(work_.stored_bytes, static_cast<unsigned int>(wire.size()));
        count(work_.redacted_fields, static_cast<unsigned int>(record.redacted_));
        if (static_cast<unsigned int>(pending_) > work_.peak_pending)
            work_.peak_pending = static_cast<unsigned int>(pending_);
        return LogStatus::ok;
    }

    // Capacity failure is transactional: caller output/sequence and queued
    // original record unchanged. No implicit dropping of an accepted line.
    [[nodiscard]] LogStatus pop(JsonWire& output, int& sequence) noexcept {
        if (pending_ == 0) { count(work_.drain_refusals); return LogStatus::empty; }
        JsonWire& record = records_[head_];
        if (!output.try_replace(record)) { count(work_.drain_refusals); return LogStatus::capacity; }
        sequence = sequences_[head_];
        count(work_.output_bytes, static_cast<unsigned int>(record.size()));
        count(work_.drained);
        record.clear();
        --pending_;
        if (pending_ == 0) head_ = 0;
        else { ++head_; if (head_ == capacity_) head_ = 0; }
        return LogStatus::ok;
    }
};

} // namespace cx
