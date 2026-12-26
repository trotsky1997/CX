#include <cx/logging/native_log.hpp>

static bool ascii(cx::ByteBuffer& out, const char* input) noexcept {
    out.clear();
    for (int i = 0; i < 64; ++i) {
        if (input[i] == 0) return true;
        if (!out.try_append(static_cast<unsigned char>(input[i]))) return false;
    }
    return false;
}

static bool bytes_equal(const cx::ByteBuffer& a, const cx::ByteBuffer& b) noexcept {
    if (a.size() != b.size()) return false;
    for (int i = 0; i < a.size(); ++i) {
        unsigned int x = 0, y = 0;
        if (!a.try_read(i, x) || !b.try_read(i, y) || x != y) return false;
    }
    return true;
}

static bool field(const cx::ModelArena& arena, cx::ModelHandle parent,
                  const char* label, cx::ModelHandle& out) noexcept {
    cx::ByteBuffer name;
    return ascii(name, label) && arena.find(parent, name, out) == cx::ModelStatus::ok;
}

static bool header(const cx::JsonWire& wire, int expected_seq, const char* expected_event,
                   cx::ModelArena& arena, cx::ModelHandle& fields) noexcept {
    if (wire.size() == 0) return false;
    unsigned int byte = 0;
    // JSONL has exactly one terminal LF. No raw C0 control from text.
    for (int i = 0; i < wire.size() - 1; ++i)
        if (!wire.try_read(i, byte) || byte < 32u) return false;
    if (!wire.try_read(wire.size() - 1, byte) || byte != 10u) return false;
    cx::JsonParseResult parsed{};
    if (cx::parse_json(wire, arena, parsed) != cx::JsonParseStatus::ok) return false;
    cx::ModelHandle root, node;
    cx::ByteBuffer text, expected;
    int seq = 0, size = 0;
    if (arena.root(root) != cx::ModelStatus::ok ||
        arena.size(root, size) != cx::ModelStatus::ok || size != 4 ||
        !field(arena, root, "seq", node) ||
        arena.integer(node, seq) != cx::ModelStatus::ok || seq != expected_seq ||
        !field(arena, root, "level", node) ||
        arena.string(node, text) != cx::ModelStatus::ok ||
        !ascii(expected, "info") || !bytes_equal(text, expected) ||
        !field(arena, root, "event", node) ||
        arena.string(node, text) != cx::ModelStatus::ok ||
        !ascii(expected, expected_event) || !bytes_equal(text, expected) ||
        !field(arena, root, "fields", fields)) return false;
    return true;
}

static bool check_public_record(const cx::JsonWire& wire, int expected_seq,
                                const cx::ByteBuffer& control_text) noexcept {
    cx::ModelArena parsed;
    cx::ModelHandle fields, node;
    if (!header(wire, expected_seq, "task.result", parsed, fields)) return false;
    cx::ByteBuffer out, marker;
    int integer = 0, size = 0;
    bool flag = false;
    if (parsed.size(fields, size) != cx::ModelStatus::ok || size != 5 ||
        !field(parsed, fields, "msg", node) ||
        parsed.string(node, out) != cx::ModelStatus::ok ||
        !bytes_equal(out, control_text) ||
        !field(parsed, fields, "int", node) ||
        parsed.integer(node, integer) != cx::ModelStatus::ok || integer != (-2147483647 - 1) ||
        !field(parsed, fields, "flag", node) ||
        parsed.boolean(node, flag) != cx::ModelStatus::ok || !flag ||
        !ascii(marker, "[REDACTED]") ||
        !field(parsed, fields, "secret", node) ||
        parsed.string(node, out) != cx::ModelStatus::ok || !bytes_equal(out, marker) ||
        !field(parsed, fields, "private", node) ||
        parsed.string(node, out) != cx::ModelStatus::ok || !bytes_equal(out, marker)) return false;
    return true;
}

int main() {
    cx::NativeLogRecord record, unready;
    cx::NativeLogSink sink;
    if (sink.capacity() != 4 || sink.try_set_capacity(-1) ||
        sink.try_set_capacity(5) || !sink.try_set_capacity(2) ||
        sink.emit(unready) != cx::LogStatus::invalid_record ||
        sink.last_sequence() != 0) return 1;

    cx::ByteBuffer event, name, value, source_copy, secret, bad_name;
    if (!ascii(event, "task.result") || record.begin(cx::LogLevel::info, event) != cx::LogStatus::ok ||
        !ascii(name, "msg") || !value.try_append('A') || !value.try_append('"') ||
        !value.try_append(92u) || !value.try_append(10u) || !value.try_append(13u) ||
        !value.try_append(9u) || !value.try_append(0u) || !value.try_append(27u) ||
        !value.try_append(0xe2u) || !value.try_append(0x82u) || !value.try_append(0xacu) ||
        !source_copy.try_replace(value) ||
        record.add_text(name, value, cx::LogExposure::public_value) != cx::LogStatus::ok) return 2;
    value.clear(); // actual owned field survives source mutation
    if (!ascii(name, "int") || record.add_integer(name, (-2147483647-1),
            cx::LogExposure::public_value) != cx::LogStatus::ok ||
        !ascii(name, "flag") || record.add_boolean(name, true, cx::LogExposure::public_value) != cx::LogStatus::ok ||
        !ascii(name, "secret") || !secret.try_append(255u) ||
        record.add_text(name, secret) != cx::LogStatus::ok ||
        !ascii(name, "private") || record.add_integer(name, 123456) != cx::LogStatus::ok ||
        record.field_count() != 5 || record.redacted_count() != 2 ||
        record.text_bytes() != 96) return 3;

    // Default redaction did not even validate the arbitrary secret octet.
    // Explicit public invalid UTF-8 is refused, without changing prior state.
    if (!ascii(name, "bad") ||
        record.add_text(name, secret, cx::LogExposure::public_value) != cx::LogStatus::invalid_value ||
        !ascii(name, "msg") || record.add_boolean(name, false,
            cx::LogExposure::public_value) != cx::LogStatus::duplicate_field ||
        !bad_name.try_append('x') || !bad_name.try_append(10u) ||
        record.add_redacted(bad_name) != cx::LogStatus::invalid_name ||
        record.begin(cx::LogLevel::info, bad_name) != cx::LogStatus::invalid_name ||
        record.begin(static_cast<cx::LogLevel>(99), event) != cx::LogStatus::invalid_level ||
        record.field_count() != 5 || record.text_bytes() != 96) return 4;

    if (sink.emit(record) != cx::LogStatus::ok ||
        sink.emit(record) != cx::LogStatus::ok ||
        sink.emit(record) != cx::LogStatus::full ||
        sink.pending() != 2 || sink.last_sequence() != 2 ||
        sink.try_set_capacity(4)) return 5;
    cx::JsonWire small, output;
    int seq = -9;
    unsigned int sentinel = 0;
    if (!small.try_set_capacity(1) || !small.try_append('x') ||
        sink.pop(small, seq) != cx::LogStatus::capacity || seq != -9 ||
        small.size() != 1 || !small.try_read(0, sentinel) || sentinel != 'x' ||
        sink.pending() != 2) return 6;
    if (sink.pop(output, seq) != cx::LogStatus::ok || seq != 1 ||
        !check_public_record(output, 1, source_copy)) return 7;
    cx::JsonWire retained;
    if (!retained.try_replace(output)) return 8;

    // Reuse record and wrap queue. Previously accepted line remains owned.
    if (!ascii(event, "second") || record.begin(cx::LogLevel::info, event) != cx::LogStatus::ok ||
        sink.emit(record) != cx::LogStatus::ok || sink.last_sequence() != 3 ||
        sink.pop(output, seq) != cx::LogStatus::ok || seq != 2 ||
        !check_public_record(output, 2, source_copy) ||
        !check_public_record(retained, 1, source_copy)) return 9;
    cx::ModelArena parsed;
    cx::ModelHandle fields;
    int field_count = -1;
    if (sink.pop(output, seq) != cx::LogStatus::ok || seq != 3 ||
        !header(output, 3, "second", parsed, fields) ||
        parsed.size(fields, field_count) != cx::ModelStatus::ok || field_count != 0) return 10;
    const int saved_size = output.size();
    if (sink.pop(output, seq) != cx::LogStatus::empty || seq != 3 ||
        output.size() != saved_size || !header(output, 3, "second", parsed, fields)) return 11;

    // A bounded valid model may require more than 512 escaped wire bytes.
    // Capacity refusal cannot publish a partial line or consume sequence.
    if (!ascii(event, "too-large") || record.begin(cx::LogLevel::info, event) != cx::LogStatus::ok) return 12;
    value.clear();
    for (int i = 0; i < 64; ++i) if (!value.try_append(0u)) return 12;
    if (!ascii(name, "first") || record.add_text(name, value, cx::LogExposure::public_value) != cx::LogStatus::ok ||
        !ascii(name, "second") || record.add_text(name, value, cx::LogExposure::public_value) != cx::LogStatus::ok ||
        sink.emit(record) != cx::LogStatus::capacity ||
        sink.pending() != 0 || sink.last_sequence() != 3) return 13;

    if (!ascii(event, "recovered") || record.begin(cx::LogLevel::info, event) != cx::LogStatus::ok ||
        sink.emit(record) != cx::LogStatus::ok || sink.pop(output, seq) != cx::LogStatus::ok ||
        seq != 4 || !header(output, 4, "recovered", parsed, fields)) return 14;

    cx::NativeLogWork work{};
    sink.observe(work);
    if (work.emit_attempts != 7u || work.accepted != 4u || work.backpressure != 1u ||
        work.invalid_records != 1u || work.serialization_refusals != 1u ||
        work.sequence_refusals != 0u || work.redacted_fields != 4u ||
        work.drained != 4u || work.drain_refusals != 2u ||
        work.stored_bytes != work.output_bytes || work.stored_bytes == 0u ||
        work.serialized_bytes == 0u || work.escape_sequences < 14u ||
        work.peak_pending != 2u || work.saturated) return 15;

    // Exact field and identifier limits. Names never contain uncontrolled
    // control bytes, and default scalar exposure is redacted.
    if (!ascii(event, "limits") || record.begin(cx::LogLevel::info, event) != cx::LogStatus::ok) return 16;
    for (int i = 0; i < 8; ++i) {
        name.clear();
        if (!name.try_append(static_cast<unsigned int>('a' + i)) ||
            record.add_boolean(name, true) != cx::LogStatus::ok) return 16;
    }
    if (!ascii(name, "ninth") || record.add_redacted(name) != cx::LogStatus::capacity ||
        record.field_count() != 8 || record.redacted_count() != 8) return 17;
    name.clear();
    for (int i = 0; i < 32; ++i) if (!name.try_append('a')) return 18;
    if (record.begin(cx::LogLevel::info, name) != cx::LogStatus::ok ||
        !name.try_append('a') || record.begin(cx::LogLevel::info, name) != cx::LogStatus::invalid_name ||
        record.field_count() != 0) return 18;

    if (!ascii(event, "budget") || record.begin(cx::LogLevel::info, event) != cx::LogStatus::ok) return 19;
    for (int i = 0; i < 3; ++i) {
        name.clear();
        if (!name.try_append(static_cast<unsigned int>('a' + i)) ||
            record.add_text(name, value, cx::LogExposure::public_value) != cx::LogStatus::ok) return 19;
    }
    if (!ascii(name, "d") ||
        record.add_text(name, value, cx::LogExposure::public_value) != cx::LogStatus::capacity ||
        record.field_count() != 3 || record.text_bytes() > 256) return 20;
    return 42;
}
