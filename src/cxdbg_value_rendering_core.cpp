// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_value_rendering_core.hpp"

#include <cstring>
#include <limits>
#include <utility>

namespace cx::debug {
namespace {

bool fits(std::size_t offset, std::size_t size, std::size_t total) {
    return offset <= total && size <= total - offset;
}

bool valid_scalar(const ScalarLayout& s, std::size_t total) {
    if (!fits(s.offset, s.size, total)) return false;
    switch (s.kind) {
    case ScalarKind::signed_integer:
    case ScalarKind::unsigned_integer:
        return s.size >= 1 && s.size <= 8;
    case ScalarKind::boolean:
        return s.size == 1;
    case ScalarKind::floating:
        return s.size == 4 || s.size == 8;
    }
    return false;
}

bool valid_case(const std::optional<TaggedCase>& c, const TaggedLayout& l) {
    if (!c) return true;
    if (l.tag_size < 8 && c->tag >= (std::uint64_t{1} << (8 * l.tag_size)))
        return false;
    switch (c->kind) {
    case CaseKind::scalar: return valid_scalar(c->scalar, l.object_size);
    case CaseKind::empty:
    case CaseKind::unavailable:
    case CaseKind::optimized_out: return true;
    }
    return false;
}

bool valid_layout(const TaggedLayout& l) {
    if (l.byte_order != ByteOrder::little && l.byte_order != ByteOrder::big)
        return false;
    if (l.tag_size == 0 || l.tag_size > 8 ||
        !fits(l.tag_offset, l.tag_size, l.object_size)) return false;
    if (!l.first && !l.second) return false;
    if (l.first && l.second && l.first->tag == l.second->tag) return false;
    return valid_case(l.first, l) && valid_case(l.second, l);
}

struct ReadResult {
    std::uint64_t bits = 0;
    bool available = false;
    bool any_available = false;
    bool optimized = false;
    bool unavailable = false;
};

ReadResult read_scalar(LocalDebugBytes local, std::size_t offset,
                       std::size_t size, ByteOrder order) {
    ReadResult r;
    r.available = true;
    for (std::size_t i = 0; i < size; ++i) {
        // The caller has already checked the range against object_size.
        const auto index = offset + i;
        ByteState state = ByteState::unavailable;
        if (index < local.bytes.size()) {
            if (local.states.empty()) state = ByteState::available;
            else if (index < local.states.size()) state = local.states[index];
        }
        if (state != ByteState::available) {
            r.available = false;
            if (state == ByteState::optimized_out) r.optimized = true;
            else r.unavailable = true;
            continue;
        }
        r.any_available = true;
        const auto shift = 8 * (order == ByteOrder::little ? i : size - 1 - i);
        r.bits |= std::uint64_t(std::to_integer<unsigned char>(local.bytes[index])) << shift;
    }
    return r;
}

Value incomplete(std::string name, const ReadResult& r) {
    if (!r.any_available && r.optimized && !r.unavailable)
        return Value::optimized_out(std::move(name), "Bytes optimized out");
    return Value::unavailable(std::move(name), r.any_available
        ? "Partial bytes" : "Bytes unavailable");
}

std::string incomplete_state(const ReadResult& r) {
    if (r.any_available) return "partial";
    return r.optimized && !r.unavailable ? "optimized-out" : "unavailable";
}

Value decode_scalar(const ScalarLayout& s, std::uint64_t bits) {
    switch (s.kind) {
    case ScalarKind::unsigned_integer:
        return Value::unsigned_integer("value", bits);
    case ScalarKind::signed_integer: {
        const auto sign = std::uint64_t{1} << (s.size * 8 - 1);
        if (!(bits & sign)) return Value::signed_integer("value", static_cast<std::int64_t>(bits));
        const auto mask = s.size == 8 ? std::numeric_limits<std::uint64_t>::max()
            : (std::uint64_t{1} << (s.size * 8)) - 1;
        return Value::signed_integer("value", -1 - static_cast<std::int64_t>((~bits) & mask));
    }
    case ScalarKind::boolean:
        if (bits > 1) return Value::unavailable("value", "Invalid boolean representation");
        return Value::boolean("value", bits != 0);
    case ScalarKind::floating:
        if (s.size == 4) {
            if constexpr (sizeof(float) == 4 && std::numeric_limits<float>::is_iec559) {
                const auto raw = static_cast<std::uint32_t>(bits);
                float value;
                std::memcpy(&value, &raw, sizeof raw);
                return Value::floating("value", static_cast<double>(value));
            }
        } else {
            if constexpr (sizeof(double) == 8 && std::numeric_limits<double>::is_iec559) {
                double value;
                std::memcpy(&value, &bits, sizeof bits);
                return Value::floating("value", value);
            }
        }
        return Value::unavailable("value", "Unsupported floating representation");
    }
    return Value::unavailable("value", "Unsupported scalar kind");
}

} // namespace

Value render_tagged_scalar(std::string name, const TaggedLayout& layout,
                           LocalDebugBytes local) {
    Value::Children fields;
    auto finish = [&]() { return Value::aggregate(std::move(name), std::move(fields)); };
    auto state = [&](const char* text) { fields.push_back(Value::string("state", text)); };
    if (!valid_layout(layout)) {
        state("unavailable");
        fields.push_back(Value::unavailable("value", "Invalid tagged layout"));
        return finish();
    }
    const auto tag = read_scalar(local, layout.tag_offset, layout.tag_size, layout.byte_order);
    if (!tag.available) {
        fields.push_back(Value::string("state", incomplete_state(tag)));
        fields.push_back(incomplete("tag", tag));
        return finish();
    }
    fields.push_back(Value::unsigned_integer("tag", tag.bits));
    const TaggedCase* selected = nullptr;
    if (layout.first && layout.first->tag == tag.bits) selected = &*layout.first;
    else if (layout.second && layout.second->tag == tag.bits) selected = &*layout.second;
    if (!selected) {
        state("unavailable");
        fields.push_back(Value::unavailable("value", "Unknown tag"));
        return finish();
    }
    fields.push_back(Value::string("case", selected->name));
    switch (selected->kind) {
    case CaseKind::empty:
        state("empty");
        break;
    case CaseKind::unavailable:
        state("unavailable");
        fields.push_back(Value::unavailable("value", "Case unavailable"));
        break;
    case CaseKind::optimized_out:
        state("optimized-out");
        fields.push_back(Value::optimized_out("value", "Case optimized out"));
        break;
    case CaseKind::scalar: {
        const auto& s = selected->scalar;
        const auto payload = read_scalar(local, s.offset, s.size, layout.byte_order);
        if (!payload.available) {
            fields.push_back(Value::string("state", incomplete_state(payload)));
            fields.push_back(incomplete("value", payload));
        } else {
            auto value = decode_scalar(s, payload.bits);
            state(value.kind() == ValueKind::unavailable ? "unavailable" : "available");
            fields.push_back(std::move(value));
        }
        break;
    }
    }
    return finish();
}

} // namespace cx::debug
