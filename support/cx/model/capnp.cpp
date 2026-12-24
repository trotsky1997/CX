// SPDX-License-Identifier: Apache-2.0
#include "capnp.hpp"
#include <algorithm>
#include <array>
#include <limits>
#include <utility>

namespace cx::model::capnp::impl {
std::string_view Error::code() const noexcept {
    switch (kind) {
    case ErrorCode::truncated: return "cx.capnp.truncated";
    case ErrorCode::trailing_data: return "cx.capnp.trailing_data";
    case ErrorCode::invalid_frame: return "cx.capnp.invalid_frame";
    case ErrorCode::limit: return "cx.capnp.limit";
    case ErrorCode::invalid_pointer: return "cx.capnp.invalid_pointer";
    case ErrorCode::out_of_bounds: return "cx.capnp.out_of_bounds";
    case ErrorCode::wrong_kind: return "cx.capnp.wrong_kind";
    case ErrorCode::invalid_text: return "cx.capnp.invalid_text";
    case ErrorCode::unsupported_capability: return "cx.capnp.unsupported_capability";
    case ErrorCode::invalid_layout: return "cx.capnp.invalid_layout";
    case ErrorCode::expired_builder: return "cx.capnp.expired_builder";
    case ErrorCode::foreign_builder: return "cx.capnp.foreign_builder";
    case ErrorCode::invalid_packed: return "cx.capnp.invalid_packed";
    case ErrorCode::stream_finished: return "cx.capnp.stream_finished";
    case ErrorCode::invalid_value: return "cx.capnp.invalid_value";
    case ErrorCode::io_error: return "cx.capnp.io_error";
    }
    return "cx.capnp.unknown";
}
namespace detail {
struct Segment { ::cx::Bytes bytes; std::size_t frame_offset; };
struct ReadState {
    std::vector<Segment> segments;
    Limits limits;
    std::uint64_t remaining;
};
struct BuildState {
    Limits limits;
    std::size_t preferred;
    std::vector<std::vector<std::byte>> segments;
    std::uint64_t words = 1;
};
std::uint64_t load(::cx::Bytes bytes, std::size_t offset, unsigned count) {
    std::uint64_t out = 0;
    for (unsigned i = 0; i < count; ++i)
        out |= static_cast<std::uint64_t>(std::to_integer<unsigned char>(bytes[offset + i])) << (i * 8);
    return out;
}
void store(::cx::MutableBytes bytes, std::size_t offset, unsigned count, std::uint64_t value) {
    for (unsigned i = 0; i < count; ++i) bytes[offset + i] = static_cast<std::byte>((value >> (i * 8)) & 255);
}
Position position(const std::shared_ptr<ReadState>& s, std::uint32_t segment, std::uint64_t word) {
    if (!s || segment >= s->segments.size()) return {segment, word, 0};
    return {segment, word, s->segments[segment].frame_offset + static_cast<std::size_t>(word) * 8};
}
Error error(ErrorCode code, std::string_view message, const std::shared_ptr<ReadState>& s,
            std::uint32_t segment, std::uint64_t word) {
    return {code, position(s, segment, word), message};
}
Result<void> range(const std::shared_ptr<ReadState>& s, std::uint32_t segment,
                   std::uint64_t word, std::uint64_t words) {
    if (!s || segment >= s->segments.size())
        return std::unexpected(error(ErrorCode::invalid_pointer, "Pointer segment is absent", s, segment, word));
    auto size = s->segments[segment].bytes.size() / 8;
    if (word > size || words > size - word)
        return std::unexpected(error(ErrorCode::out_of_bounds, "Object exceeds its segment", s, segment, word));
    return {};
}
Result<void> charge(const std::shared_ptr<ReadState>& s, std::uint64_t words,
                    std::uint32_t segment, std::uint64_t word) {
    words = std::max<std::uint64_t>(words, 1);
    if (words > s->remaining)
        return std::unexpected(error(ErrorCode::limit, "Traversal word budget exceeded", s, segment, word));
    s->remaining -= words;
    return {};
}
unsigned element_bits(ElementSize size) {
    switch (size) {
    case ElementSize::empty: return 0;
    case ElementSize::bit: return 1;
    case ElementSize::byte: return 8;
    case ElementSize::two_bytes: return 16;
    case ElementSize::four_bytes: return 32;
    case ElementSize::eight_bytes: case ElementSize::pointer: return 64;
    case ElementSize::composite: return 0;
    }
    return 0;
}
bool utf8(std::string_view text) {
    for (std::size_t i = 0; i < text.size();) {
        auto first = static_cast<unsigned char>(text[i++]);
        if (first < 0x80) continue;
        unsigned follow; std::uint32_t cp, minimum;
        if (first >= 0xc2 && first <= 0xdf) { follow = 1; cp = first & 0x1f; minimum = 0x80; }
        else if (first >= 0xe0 && first <= 0xef) { follow = 2; cp = first & 0x0f; minimum = 0x800; }
        else if (first >= 0xf0 && first <= 0xf4) { follow = 3; cp = first & 7; minimum = 0x10000; }
        else return false;
        if (follow > text.size() - i) return false;
        for (unsigned j = 0; j < follow; ++j) {
            auto b = static_cast<unsigned char>(text[i++]);
            if ((b & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (b & 0x3f);
        }
        if (cp < minimum || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return false;
    }
    return true;
}
struct Frame { std::vector<Segment> segments; std::size_t consumed; };
Result<Frame> frame(::cx::Bytes bytes, Limits limits) {
    if (bytes.size() < 4) return std::unexpected(Error{ErrorCode::truncated, {0, 0, bytes.size()}, "Incomplete segment table"});
    const auto count64 = load(bytes, 0, 4) + 1;
    if (count64 > limits.max_segments || count64 > std::numeric_limits<std::uint32_t>::max())
        return std::unexpected(Error{ErrorCode::limit, {}, "Segment count exceeds the configured limit"});
    auto count = static_cast<std::size_t>(count64);
    if (count > (std::numeric_limits<std::size_t>::max() / 4) - 2)
        return std::unexpected(Error{ErrorCode::invalid_frame, {}, "Segment table size overflows"});
    const auto table = ((count + 2) & ~std::size_t(1)) * 4;
    if (table > limits.max_message_bytes)
        return std::unexpected(Error{ErrorCode::limit, {}, "Segment table exceeds the message limit"});
    if (bytes.size() < table)
        return std::unexpected(Error{ErrorCode::truncated, {0, 0, bytes.size()}, "Incomplete segment table"});
    std::size_t total = table;
    std::vector<std::size_t> sizes; sizes.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        auto words = load(bytes, (i + 1) * 4, 4);
        if (words > limits.max_segment_words || words > (limits.max_message_bytes - total) / 8)
            return std::unexpected(Error{ErrorCode::limit, {static_cast<std::uint32_t>(i), 0, (i + 1) * 4}, "Segment size exceeds the message limit"});
        if (i == 0 && words == 0)
            return std::unexpected(Error{ErrorCode::invalid_frame, {}, "Segment zero must contain a root pointer"});
        sizes.push_back(static_cast<std::size_t>(words) * 8); total += sizes.back();
    }
    if (bytes.size() < total)
        return std::unexpected(Error{ErrorCode::truncated, {0, 0, bytes.size()}, "Incomplete message body"});
    Frame out{{}, total}; out.segments.reserve(count);
    std::size_t offset = table;
    for (auto size : sizes) { out.segments.push_back({bytes.subspan(offset, size), offset}); offset += size; }
    return out;
}
Result<Object> resolve(const std::shared_ptr<ReadState>& s, std::uint32_t segment,
                       std::uint64_t pointer, std::size_t depth, bool absent) {
    if (absent) return Object{};
    auto checked = range(s, segment, pointer, 1);
    if (!checked) return std::unexpected(checked.error());
    auto raw = load(s->segments[segment].bytes, static_cast<std::size_t>(pointer) * 8, 8);
    if (raw == 0) return Object{};
    if (depth >= s->limits.max_depth)
        return std::unexpected(error(ErrorCode::limit, "Pointer nesting limit exceeded", s, segment, pointer));
    std::uint64_t target = 0;
    bool direct = false;
    if ((raw & 3) == 2) {
        const bool twice = (raw & 4) != 0;
        auto landing = (raw >> 3) & 0x1fffffff;
        auto landing_segment = static_cast<std::uint32_t>(raw >> 32);
        auto available = range(s, landing_segment, landing, twice ? 2 : 1);
        if (!available) return std::unexpected(available.error());
        auto paid = charge(s, twice ? 2 : 1, landing_segment, landing);
        if (!paid) return std::unexpected(paid.error());
        auto first = load(s->segments[landing_segment].bytes, static_cast<std::size_t>(landing) * 8, 8);
        if (twice) {
            if ((first & 7) != 2)
                return std::unexpected(error(ErrorCode::invalid_pointer, "Double-far landing pad must start with a single far pointer", s, landing_segment, landing));
            segment = static_cast<std::uint32_t>(first >> 32);
            target = (first >> 3) & 0x1fffffff;
            raw = load(s->segments[landing_segment].bytes, static_cast<std::size_t>(landing + 1) * 8, 8);
            if ((raw & 3) > 1 || ((raw >> 2) & 0x3fffffff) != 0)
                return std::unexpected(error(ErrorCode::invalid_pointer, "Invalid double-far object tag", s, landing_segment, landing + 1));
            direct = true;
        } else {
            segment = landing_segment; pointer = landing; raw = first;
            if ((raw & 3) > 1)
                return std::unexpected(error(ErrorCode::invalid_pointer, "Invalid single-far landing pad", s, segment, pointer));
        }
    }
    if ((raw & 3) == 3)
        return std::unexpected(error(ErrorCode::unsupported_capability, "Capability pointers are outside the data codec", s, segment, pointer));
    if ((raw & 3) > 1)
        return std::unexpected(error(ErrorCode::invalid_pointer, "Unexpected far pointer tag", s, segment, pointer));
    if (!direct) {
        auto encoded = static_cast<std::int64_t>((raw >> 2) & 0x3fffffff);
        if (encoded & (std::int64_t(1) << 29)) encoded -= (std::int64_t(1) << 30);
        const auto signed_target = static_cast<std::int64_t>(pointer) + 1 + encoded;
        if (signed_target < 0)
            return std::unexpected(error(ErrorCode::out_of_bounds, "Relative pointer precedes its segment", s, segment, pointer));
        target = static_cast<std::uint64_t>(signed_target);
    }
    Object out; out.segment = segment; out.word = target; out.null = false;
    if ((raw & 3) == 0) {
        out.layout = {static_cast<std::uint16_t>(raw >> 32), static_cast<std::uint16_t>(raw >> 48)};
        out.words = static_cast<std::uint64_t>(out.layout.data_words) + out.layout.pointer_count;
        out.data_bits = static_cast<std::uint64_t>(out.layout.data_words) * 64;
    } else {
        out.list = true; out.element = static_cast<ElementSize>((raw >> 32) & 7);
        const auto count = raw >> 35;
        out.count = count;
        if (out.element == ElementSize::composite) {
            auto tag_range = range(s, segment, target, 1);
            if (!tag_range) return std::unexpected(tag_range.error());
            auto tag = load(s->segments[segment].bytes, static_cast<std::size_t>(target) * 8, 8);
            if ((tag & 3) != 0)
                return std::unexpected(error(ErrorCode::invalid_pointer, "Composite list tag is not a struct tag", s, segment, target));
            out.count = (tag >> 2) & 0x3fffffff;
            out.layout = {static_cast<std::uint16_t>(tag >> 32), static_cast<std::uint16_t>(tag >> 48)};
            const auto stride = static_cast<std::uint64_t>(out.layout.data_words) + out.layout.pointer_count;
            if (stride != 0 && out.count > count / stride)
                return std::unexpected(error(ErrorCode::out_of_bounds, "Composite element count exceeds the list extent", s, segment, target));
            out.words = count; ++out.word;
            auto body = range(s, segment, target, count + 1);
            if (!body) return std::unexpected(body.error());
        } else out.words = (count * element_bits(out.element) + 63) / 64;
        if (out.count > s->limits.max_list_elements)
            return std::unexpected(error(ErrorCode::limit, "List element budget exceeded", s, segment, target));
    }
    auto extent = range(s, segment, out.word, out.words);
    if (!extent) return std::unexpected(extent.error());
    auto cost = out.words + (out.list && out.element == ElementSize::composite ? 1 : 0);
    if (out.list && (out.element == ElementSize::empty || (out.element == ElementSize::composite && out.layout == StructLayout{})))
        cost = std::max(cost, out.count);
    auto paid = charge(s, cost, segment, target);
    if (!paid) return std::unexpected(paid.error());
    return out;
}
Result<std::uint64_t> read_bits(const std::shared_ptr<ReadState>& s, const Object& object,
                              std::uint64_t offset, unsigned width) {
    if (width != 1 && (offset % width) != 0)
        return std::unexpected(error(ErrorCode::invalid_layout, "Scalar field is not aligned to its wire width", s, object.segment, object.word));
    const auto available = object.list ? object.words * 64 : object.data_bits;
    if (offset > available || width > available - offset || object.null) return 0;
    const auto start = static_cast<std::uint64_t>(object.bit_start) + offset;
    auto checked = range(s, object.segment, object.word + start / 64, (start % 64 + width + 63) / 64);
    if (!checked) return std::unexpected(checked.error());
    auto bytes = s->segments[object.segment].bytes;
    auto byte = static_cast<std::size_t>(object.word * 8 + start / 8);
    if (width == 1) return (std::to_integer<unsigned>(bytes[byte]) >> (start % 8)) & 1;
    return load(bytes, byte, width / 8);
}
} // namespace detail

Result<Reader> Reader::parse_one(::cx::Bytes input, Limits limits) {
    auto parsed = detail::frame(input, limits);
    if (!parsed) return std::unexpected(parsed.error());
    auto state = std::make_shared<detail::ReadState>();
    state->segments = std::move(parsed->segments); state->limits = limits; state->remaining = limits.traversal_words;
    return Reader(std::move(state), parsed->consumed);
}
Result<Reader> Reader::parse(::cx::Bytes input, Limits limits) {
    auto reader = parse_one(input, limits);
    if (!reader) return std::unexpected(reader.error());
    if (reader->consumed_bytes() != input.size())
        return std::unexpected(Error{ErrorCode::trailing_data, {0, 0, reader->consumed_bytes()}, "More bytes follow the first message"});
    return std::move(*reader);
}
PointerReader Reader::root() const { return PointerReader(state_, 0, 0, 0, !state_); }
std::size_t Reader::segment_count() const noexcept { return state_ ? state_->segments.size() : 0; }
std::uint64_t Reader::remaining_traversal_words() const noexcept { return state_ ? state_->remaining : 0; }
PointerReader::PointerReader(std::shared_ptr<detail::ReadState> state, std::uint32_t segment,
                             std::uint64_t word, std::size_t depth, bool absent)
    : state_(std::move(state)), segment_(segment), word_(word), depth_(depth), absent_(absent) {}
bool PointerReader::is_null() const noexcept {
    return absent_ || !state_ || detail::load(state_->segments[segment_].bytes, static_cast<std::size_t>(word_) * 8, 8) == 0;
}
Position PointerReader::position() const noexcept { return detail::position(state_, segment_, word_); }
Result<std::uint32_t> PointerReader::capability_index() const {
    if (absent_ || !state_)
        return std::unexpected(Error{ErrorCode::wrong_kind, position(), "An RPC capability pointer was required"});
    auto available = detail::range(state_,segment_,word_,1);
    if (!available) return std::unexpected(available.error());
    if (depth_>=state_->limits.max_depth)
        return std::unexpected(Error{ErrorCode::limit,position(),"Capability pointer nesting limit exceeded"});
    const auto raw=detail::load(state_->segments[segment_].bytes,static_cast<std::size_t>(word_)*8,8);
    if ((raw&3)!=3)
        return std::unexpected(Error{ErrorCode::wrong_kind,position(),"An RPC capability pointer was required"});
    if ((raw&0xffffffffu)!=3u)
        return std::unexpected(Error{ErrorCode::invalid_pointer,position(),"Reserved capability pointer bits are nonzero"});
    auto paid=detail::charge(state_,1,segment_,word_);
    if (!paid) return std::unexpected(paid.error());
    return static_cast<std::uint32_t>(raw>>32);
}
Result<StructReader> PointerReader::as_struct() const {
    auto object = detail::resolve(state_, segment_, word_, depth_, absent_);
    if (!object) return std::unexpected(object.error());
    if (object->list) return std::unexpected(Error{ErrorCode::wrong_kind, position(), "A struct pointer was required"});
    return StructReader(state_, *object, depth_ + 1);
}
Result<ListReader> PointerReader::as_list() const {
    auto object = detail::resolve(state_, segment_, word_, depth_, absent_);
    if (!object) return std::unexpected(object.error());
    if (!object->null && !object->list)
        return std::unexpected(Error{ErrorCode::wrong_kind, position(), "A list pointer was required"});
    object->list = true;
    return ListReader(state_, *object, depth_ + 1);
}
Result<::cx::Bytes> PointerReader::data(::cx::Bytes default_value) const {
    if (is_null()) return default_value;
    auto list = as_list();
    if (!list) return std::unexpected(list.error());
    if (list->object_.element != ElementSize::byte)
        return std::unexpected(Error{ErrorCode::wrong_kind, position(), "Data requires a byte list"});
    return state_->segments[list->object_.segment].bytes.subspan(static_cast<std::size_t>(list->object_.word) * 8, static_cast<std::size_t>(list->size()));
}
Result<std::string_view> PointerReader::text(std::string_view default_value) const {
    if (is_null()) return default_value;
    auto bytes = data();
    if (!bytes) return std::unexpected(bytes.error());
    if (bytes->empty() || bytes->back() != std::byte{})
        return std::unexpected(Error{ErrorCode::invalid_text, position(), "Text must end with a zero byte"});
    std::string_view text(reinterpret_cast<const char*>(bytes->data()), bytes->size() - 1);
    if (!detail::utf8(text)) return std::unexpected(Error{ErrorCode::invalid_text, position(), "Text is not well-formed UTF-8"});
    return text;
}
Position StructReader::position() const noexcept { return detail::position(state_, object_.segment, object_.word); }
PointerReader StructReader::pointer(std::size_t index) const {
    const bool missing = object_.null || index >= object_.layout.pointer_count;
    return PointerReader(state_, object_.segment, object_.word + object_.layout.data_words + index, depth_, missing);
}
Position ListReader::position() const noexcept { return detail::position(state_, object_.segment, object_.word); }
Result<StructReader> ListReader::structure(std::size_t index) const {
    if (index >= size()) return std::unexpected(Error{ErrorCode::out_of_bounds, position(), "List index is outside the list"});
    auto entry = object_; entry.list = false; entry.count = 0; entry.has_landing = false; entry.bit_start = 0;
    if (object_.element == ElementSize::composite) {
        auto stride = static_cast<std::uint64_t>(object_.layout.data_words) + object_.layout.pointer_count;
        entry.word += index * stride; entry.words = stride;
        entry.data_bits = static_cast<std::uint64_t>(entry.layout.data_words) * 64;
    } else if (object_.element == ElementSize::pointer) {
        entry.word += index; entry.layout = {0, 1}; entry.words = 1; entry.data_bits = 0;
    } else if (object_.element == ElementSize::bit) {
        return std::unexpected(Error{ErrorCode::wrong_kind, position(), "Bit lists cannot be upgraded to struct lists"});
    } else {
        auto width = detail::element_bits(object_.element);
        auto start = static_cast<std::uint64_t>(index) * width;
        entry.word += start / 64; entry.bit_start = static_cast<std::uint8_t>(start % 64);
        entry.layout = {}; entry.data_bits = width; entry.words = width == 0 ? 0 : 1;
    }
    return StructReader(state_, entry, depth_);
}
Result<PointerReader> ListReader::pointer(std::size_t index) const {
    if (index >= size()) return std::unexpected(Error{ErrorCode::out_of_bounds, position(), "List index is outside the list"});
    if (object_.element == ElementSize::composite) {
        auto entry = structure(index);
        if (!entry) return std::unexpected(entry.error());
        return entry->pointer(0);
    }
    if (object_.element != ElementSize::pointer)
        return std::unexpected(Error{ErrorCode::wrong_kind, position(), "A pointer list was required"});
    return PointerReader(state_, object_.segment, object_.word + index, depth_);
}

namespace detail {
Error build_error(ErrorCode code, std::string_view message, std::uint32_t segment = 0, std::uint64_t word = 0) {
    return {code, {segment, word, 0}, message};
}
Result<std::shared_ptr<BuildState>> alive(const std::weak_ptr<BuildState>& weak) {
    auto state = weak.lock();
    if (!state) return std::unexpected(build_error(ErrorCode::expired_builder, "The owning Builder no longer exists"));
    return state;
}
struct Allocation { std::uint32_t segment; std::uint64_t word; };
Result<Allocation> allocate(const std::shared_ptr<BuildState>& s, std::uint64_t words) {
    if (words > s->limits.max_segment_words || words > std::numeric_limits<std::uint32_t>::max() ||
        words > s->limits.max_message_bytes / 8 || s->words > s->limits.max_message_bytes / 8 - words)
        return std::unexpected(build_error(ErrorCode::limit, "Builder arena exceeds its configured limit"));
    std::size_t id = s->segments.size() - 1;
    auto used = s->segments[id].size() / 8;
    auto capacity = std::min(s->limits.max_segment_words, std::max<std::size_t>(s->preferred, static_cast<std::size_t>(words)));
    if (used > capacity || words > capacity - used) {
        if (s->segments.size() >= s->limits.max_segments || s->segments.size() >= std::numeric_limits<std::uint32_t>::max())
            return std::unexpected(build_error(ErrorCode::limit, "Builder segment count exceeds its configured limit"));
        s->segments.emplace_back(); id = s->segments.size() - 1; used = 0;
    }
    s->segments[id].resize((used + static_cast<std::size_t>(words)) * 8, std::byte{});
    s->words += words;
    return Allocation{static_cast<std::uint32_t>(id), used};
}
std::uint64_t tag(const Object& object) {
    if (!object.list)
        return (static_cast<std::uint64_t>(object.layout.data_words) << 32) |
               (static_cast<std::uint64_t>(object.layout.pointer_count) << 48);
    return 1 | (static_cast<std::uint64_t>(object.element) << 32) |
        ((object.element == ElementSize::composite ? object.words : object.count) << 35);
}
Result<std::uint64_t> relative_tag(const Object& object, std::uint64_t pointer) {
    if (!object.list && object.words == 0) return std::uint64_t{0xfffffffc};
    const auto target = object.word - (object.list && object.element == ElementSize::composite ? 1 : 0);
    auto offset = static_cast<std::int64_t>(target) - static_cast<std::int64_t>(pointer) - 1;
    if (offset < -(std::int64_t(1) << 29) || offset >= (std::int64_t(1) << 29))
        return std::unexpected(build_error(ErrorCode::limit, "Relative pointer exceeds the signed 30-bit range", object.segment, pointer));
    return tag(object) | ((static_cast<std::uint64_t>(offset) & 0x3fffffff) << 2);
}
Result<void> link(const std::shared_ptr<BuildState>& s, std::uint32_t segment,
                  std::uint64_t word, const Object& object) {
    if (segment >= s->segments.size() || word >= s->segments[segment].size() / 8)
        return std::unexpected(build_error(ErrorCode::out_of_bounds, "Builder pointer slot is outside its segment", segment, word));
    std::uint64_t encoded;
    if (object.null) encoded = 0;
    else if (segment == object.segment || (!object.list && object.words == 0)) {
        auto raw = relative_tag(object, word);
        if (!raw) return std::unexpected(raw.error());
        encoded = *raw;
    } else if (object.has_landing && object.landing < (std::uint64_t(1) << 29)) {
        encoded = 2 | (object.landing << 3) | (static_cast<std::uint64_t>(object.segment) << 32);
    } else {
        if (object.word >= (std::uint64_t(1) << 29))
            return std::unexpected(build_error(ErrorCode::limit, "Far pointer exceeds its 29-bit object offset", object.segment, object.word));
        auto landing = allocate(s, 2);
        if (!landing) return std::unexpected(landing.error());
        if (landing->word >= (std::uint64_t(1) << 29))
            return std::unexpected(build_error(ErrorCode::limit, "Far landing pad exceeds its 29-bit offset"));
        auto& bytes = s->segments[landing->segment];
        store(bytes, static_cast<std::size_t>(landing->word) * 8, 8,
              2 | ((object.word - (object.list && object.element == ElementSize::composite ? 1 : 0)) << 3) | (static_cast<std::uint64_t>(object.segment) << 32));
        store(bytes, static_cast<std::size_t>(landing->word + 1) * 8, 8, tag(object));
        encoded = 6 | (landing->word << 3) | (static_cast<std::uint64_t>(landing->segment) << 32);
    }
    store(s->segments[segment], static_cast<std::size_t>(word) * 8, 8, encoded);
    return {};
}
Result<Object> object(const std::shared_ptr<BuildState>& s, bool list, StructLayout layout,
                      ElementSize element, std::size_t count) {
    Object out; out.null = false; out.list = list; out.layout = layout; out.element = element; out.count = count;
    if (list) {
        const auto count_limit = std::uint64_t(1) << (element == ElementSize::composite ? 30 : 29);
        if (count > s->limits.max_list_elements || count >= count_limit)
            return std::unexpected(build_error(ErrorCode::limit, "List element count exceeds its limit"));
        if (element == ElementSize::composite) {
            auto stride = static_cast<std::uint64_t>(layout.data_words) + layout.pointer_count;
            if (stride && count > ((std::uint64_t(1) << 29) - 1) / stride)
                return std::unexpected(build_error(ErrorCode::limit, "Composite list extent exceeds 29 bits"));
            out.words = stride * count;
        } else out.words = (static_cast<std::uint64_t>(count) * element_bits(element) + 63) / 64;
    } else {
        out.words = static_cast<std::uint64_t>(layout.data_words) + layout.pointer_count;
        out.data_bits = static_cast<std::uint64_t>(layout.data_words) * 64;
    }
    const auto tag_words = list && element == ElementSize::composite ? 1 : 0;
    auto allocation = allocate(s, 1 + tag_words + out.words);
    if (!allocation) return std::unexpected(allocation.error());
    out.segment = allocation->segment; out.landing = allocation->word; out.has_landing = true;
    out.word = out.landing + 1 + tag_words;
    auto encoded = relative_tag(out, out.landing);
    if (!encoded) return std::unexpected(encoded.error());
    store(s->segments[out.segment], static_cast<std::size_t>(out.landing) * 8, 8, *encoded);
    if (tag_words) {
        store(s->segments[out.segment], static_cast<std::size_t>(out.word - 1) * 8, 8,
              (static_cast<std::uint64_t>(count) << 2) |
              (static_cast<std::uint64_t>(layout.data_words) << 32) |
              (static_cast<std::uint64_t>(layout.pointer_count) << 48));
    }
    return out;
}
Result<void> write_bits(const std::weak_ptr<BuildState>& weak, const Object& object,
                        std::uint64_t offset, unsigned width, std::uint64_t bits) {
    auto locked = alive(weak);
    if (!locked) return std::unexpected(locked.error());
    const auto available = object.list ? object.words * 64 : object.data_bits;
    if (object.null || offset > available || width > available - offset)
        return std::unexpected(build_error(ErrorCode::out_of_bounds, "Scalar field exceeds its allocated data section", object.segment, object.word));
    if (width != 1 && offset % width != 0)
        return std::unexpected(build_error(ErrorCode::invalid_layout, "Scalar field is not aligned to its wire width", object.segment, object.word));
    auto& bytes = (*locked)->segments[object.segment];
    auto start = offset + object.bit_start;
    auto byte = static_cast<std::size_t>(object.word * 8 + start / 8);
    if (width == 1) {
        auto mask = 1u << (start % 8);
        auto current = std::to_integer<unsigned>(bytes[byte]);
        bytes[byte] = static_cast<std::byte>((current & ~mask) | ((bits & 1) ? mask : 0));
    } else store(bytes, byte, width / 8, bits);
    return {};
}
} // namespace detail

Builder::Builder(Limits limits, std::size_t preferred_segment_words)
    : state_(std::make_shared<detail::BuildState>()) {
    state_->limits = limits; state_->preferred = std::max<std::size_t>(preferred_segment_words, 1);
    state_->segments.emplace_back(8, std::byte{});
}
PointerBuilder Builder::root() { return PointerBuilder(state_, 0, 0); }
std::size_t Builder::segment_count() const noexcept { return state_ ? state_->segments.size() : 0; }
Result<::cx::Buffer> Builder::finish() const {
    if (!state_) return std::unexpected(detail::build_error(ErrorCode::expired_builder, "The Builder was moved from"));
    auto count = state_->segments.size();
    if (count > state_->limits.max_segments || count > std::numeric_limits<std::uint32_t>::max())
        return std::unexpected(detail::build_error(ErrorCode::limit, "Segment count exceeds the configured limit"));
    auto header = ((count + 2) & ~std::size_t(1)) * 4;
    if (header > state_->limits.max_message_bytes || state_->words > (state_->limits.max_message_bytes - header) / 8)
        return std::unexpected(detail::build_error(ErrorCode::limit, "Framed message exceeds its byte limit"));
    auto output = ::cx::Buffer::with_size(header + static_cast<std::size_t>(state_->words) * 8);
    auto bytes = output.bytes();
    detail::store(bytes, 0, 4, count - 1);
    std::size_t destination = header;
    for (std::size_t i = 0; i < count; ++i) {
        auto words = state_->segments[i].size() / 8;
        if (words > state_->limits.max_segment_words || words > std::numeric_limits<std::uint32_t>::max())
            return std::unexpected(detail::build_error(ErrorCode::limit, "Segment size exceeds its configured limit"));
        detail::store(bytes, (i + 1) * 4, 4, words);
        std::copy(state_->segments[i].begin(), state_->segments[i].end(), bytes.begin() + destination);
        destination += words * 8;
    }
    return output;
}
Result<::cx::Buffer> Builder::finish_packed() const {
    auto output = finish();
    if (!output) return std::unexpected(output.error());
    return pack(output->bytes(), state_->limits);
}
PointerBuilder::PointerBuilder(std::weak_ptr<detail::BuildState> state, std::uint32_t segment, std::uint64_t word)
    : state_(std::move(state)), segment_(segment), word_(word) {}
Result<void> PointerBuilder::clear() {
    auto state = detail::alive(state_);
    if (!state) return std::unexpected(state.error());
    return detail::link(*state, segment_, word_, detail::Object{});
}
Result<void> PointerBuilder::set_capability_index(std::uint32_t index) {
    auto owner=detail::alive(state_);
    if(!owner)return std::unexpected(owner.error());
    auto& arena=**owner;
    if(segment_>=arena.segments.size()||word_>=arena.segments[segment_].size()/8)
        return std::unexpected(detail::build_error(ErrorCode::out_of_bounds,"Builder capability pointer slot is outside its segment",segment_,word_));
    detail::store(arena.segments[segment_],static_cast<std::size_t>(word_)*8,8,
        (static_cast<std::uint64_t>(index)<<32)|3u);
    return {};
}
Result<StructBuilder> PointerBuilder::init_struct(StructLayout layout) {
    auto state = detail::alive(state_);
    if (!state) return std::unexpected(state.error());
    auto object = detail::object(*state, false, layout, ElementSize::empty, 0);
    if (!object) return std::unexpected(object.error());
    auto linked = detail::link(*state, segment_, word_, *object);
    if (!linked) return std::unexpected(linked.error());
    return StructBuilder(state_, *object);
}
Result<ListBuilder> PointerBuilder::init_list(ElementSize element, std::size_t count) {
    if (element == ElementSize::composite)
        return std::unexpected(detail::build_error(ErrorCode::invalid_layout, "Composite lists require an explicit struct layout"));
    if (static_cast<unsigned>(element) > 7)
        return std::unexpected(detail::build_error(ErrorCode::invalid_layout, "Unknown list element size"));
    auto state = detail::alive(state_);
    if (!state) return std::unexpected(state.error());
    auto object = detail::object(*state, true, {}, element, count);
    if (!object) return std::unexpected(object.error());
    auto linked = detail::link(*state, segment_, word_, *object);
    if (!linked) return std::unexpected(linked.error());
    return ListBuilder(state_, *object);
}
Result<ListBuilder> PointerBuilder::init_struct_list(StructLayout layout, std::size_t count) {
    auto state = detail::alive(state_);
    if (!state) return std::unexpected(state.error());
    auto object = detail::object(*state, true, layout, ElementSize::composite, count);
    if (!object) return std::unexpected(object.error());
    auto linked = detail::link(*state, segment_, word_, *object);
    if (!linked) return std::unexpected(linked.error());
    return ListBuilder(state_, *object);
}
Result<void> PointerBuilder::set_data(::cx::Bytes input) {
    auto list = init_list(ElementSize::byte, input.size());
    if (!list) return std::unexpected(list.error());
    auto state = detail::alive(state_);
    if (!state) return std::unexpected(state.error());
    auto& bytes = (*state)->segments[list->object_.segment];
    std::copy(input.begin(), input.end(), bytes.begin() + static_cast<std::size_t>(list->object_.word) * 8);
    return {};
}
Result<void> PointerBuilder::set_text(std::string_view text) {
    if (!detail::utf8(text)) return std::unexpected(detail::build_error(ErrorCode::invalid_text, "Text is not well-formed UTF-8"));
    if (text.size() == std::numeric_limits<std::size_t>::max())
        return std::unexpected(detail::build_error(ErrorCode::limit, "Text length overflows"));
    auto list = init_list(ElementSize::byte, text.size() + 1);
    if (!list) return std::unexpected(list.error());
    auto state = detail::alive(state_);
    if (!state) return std::unexpected(state.error());
    auto& bytes = (*state)->segments[list->object_.segment];
    const auto start = static_cast<std::size_t>(list->object_.word) * 8;
    for (std::size_t i = 0; i < text.size(); ++i) bytes[start + i] = static_cast<std::byte>(static_cast<unsigned char>(text[i]));
    bytes[start + text.size()] = std::byte{};
    return {};
}
Result<void> PointerBuilder::set(const StructBuilder& object) {
    auto state = detail::alive(state_); auto owner = detail::alive(object.state_);
    if (!state) return std::unexpected(state.error());
    if (!owner) return std::unexpected(owner.error());
    if (state->get() != owner->get()) return std::unexpected(detail::build_error(ErrorCode::foreign_builder, "An object belongs to a different Builder"));
    return detail::link(*state, segment_, word_, object.object_);
}
Result<void> PointerBuilder::set(const ListBuilder& object) {
    auto state = detail::alive(state_); auto owner = detail::alive(object.state_);
    if (!state) return std::unexpected(state.error());
    if (!owner) return std::unexpected(owner.error());
    if (state->get() != owner->get()) return std::unexpected(detail::build_error(ErrorCode::foreign_builder, "An object belongs to a different Builder"));
    return detail::link(*state, segment_, word_, object.object_);
}
Result<PointerBuilder> StructBuilder::pointer(std::size_t index) {
    if (index >= object_.layout.pointer_count)
        return std::unexpected(detail::build_error(ErrorCode::out_of_bounds, "Pointer field exceeds its allocated pointer section"));
    auto state = detail::alive(state_);
    if (!state) return std::unexpected(state.error());
    return PointerBuilder(state_, object_.segment, object_.word + object_.layout.data_words + index);
}
Result<StructBuilder> ListBuilder::structure(std::size_t index) {
    if (index >= size()) return std::unexpected(detail::build_error(ErrorCode::out_of_bounds, "List index is outside the list"));
    if (object_.element != ElementSize::composite)
        return std::unexpected(detail::build_error(ErrorCode::wrong_kind, "A composite struct list was required"));
    auto state = detail::alive(state_);
    if (!state) return std::unexpected(state.error());
    auto item = object_; item.list = false; item.has_landing = false; item.count = 0;
    item.words = static_cast<std::uint64_t>(item.layout.data_words) + item.layout.pointer_count;
    item.word += index * item.words; item.data_bits = static_cast<std::uint64_t>(item.layout.data_words) * 64;
    return StructBuilder(state_, item);
}
Result<PointerBuilder> ListBuilder::pointer(std::size_t index) {
    if (index >= size()) return std::unexpected(detail::build_error(ErrorCode::out_of_bounds, "List index is outside the list"));
    if (object_.element == ElementSize::composite) {
        auto item = structure(index);
        if (!item) return std::unexpected(item.error());
        return item->pointer(0);
    }
    if (object_.element != ElementSize::pointer)
        return std::unexpected(detail::build_error(ErrorCode::wrong_kind, "A pointer list was required"));
    auto state = detail::alive(state_);
    if (!state) return std::unexpected(state.error());
    return PointerBuilder(state_, object_.segment, object_.word + index);
}

namespace detail {
Result<std::size_t> expand(::cx::Bytes input, std::vector<std::byte>& output, Limits limits) {
    std::size_t used = 0;
    while (used < input.size()) {
        const auto start = used;
        const auto tag = std::to_integer<unsigned char>(input[start]);
        const auto selected = static_cast<unsigned>(std::popcount(static_cast<unsigned>(tag)));
        if (input.size() - start < 1 + selected) break;
        auto end = start + 1 + selected;
        std::size_t extra = 0;
        if (tag == 0 || tag == 255) {
            if (end == input.size()) break;
            extra = std::to_integer<unsigned char>(input[end++]);
            if (tag == 255 && extra * 8 > input.size() - end) break;
        }
        const auto appended = (extra + 1) * 8;
        if (appended > limits.max_message_bytes || output.size() > limits.max_message_bytes - appended)
            return std::unexpected(Error{ErrorCode::limit, {0, 0, start}, "Unpacked transport buffer exceeds its byte limit"});
        const auto destination = output.size();
        output.resize(destination + appended, std::byte{});
        auto source = start + 1;
        for (unsigned bit = 0; bit < 8; ++bit)
            if (tag & (1u << bit)) output[destination + bit] = input[source++];
        if (tag == 255) {
            std::copy(input.begin() + end, input.begin() + end + extra * 8, output.begin() + destination + 8);
            end += extra * 8;
        }
        used = end;
    }
    return used;
}
} // namespace detail
Result<::cx::Buffer> pack(::cx::Bytes input, Limits limits) {
    if (input.size() % 8 != 0) return std::unexpected(Error{ErrorCode::invalid_packed, {}, "Packed input must contain complete words"});
    if (input.size() > limits.max_message_bytes)
        return std::unexpected(Error{ErrorCode::limit, {}, "Unpacked input exceeds its byte limit"});
    std::vector<std::byte> output;
    for (std::size_t word = 0; word < input.size();) {
        unsigned tag = 0;
        for (unsigned bit = 0; bit < 8; ++bit) if (input[word + bit] != std::byte{}) tag |= 1u << bit;
        output.push_back(static_cast<std::byte>(tag));
        for (unsigned bit = 0; bit < 8; ++bit) if (tag & (1u << bit)) output.push_back(input[word + bit]);
        word += 8;
        if (tag == 0) {
            unsigned extra = 0;
            while (extra < 255 && input.size() - word >= 8) {
                bool zero = true;
                for (unsigned i = 0; i < 8; ++i) zero = zero && input[word + i] == std::byte{};
                if (!zero) break;
                ++extra; word += 8;
            }
            output.push_back(static_cast<std::byte>(extra));
        } else if (tag == 255) {
            // A zero-length raw run is a standard packed representation.
            output.push_back(std::byte{});
        }
    }
    return ::cx::Buffer::copy(output);
}
Result<::cx::Buffer> unpack(::cx::Bytes input, Limits limits) {
    std::vector<std::byte> output;
    auto used = detail::expand(input, output, limits);
    if (!used) return std::unexpected(used.error());
    if (*used != input.size()) return std::unexpected(Error{ErrorCode::invalid_packed, {0, 0, *used}, "Packed word or run is incomplete"});
    return ::cx::Buffer::copy(output);
}
Result<void> FrameDecoder::expand_available() {
    if (!packed_) {
        if (input_.size() > limits_.max_message_bytes || unpacked_.size() > limits_.max_message_bytes - input_.size())
            return std::unexpected(Error{ErrorCode::limit, {}, "Transport buffer exceeds its byte limit"});
        unpacked_.insert(unpacked_.end(), input_.begin(), input_.end()); input_.clear();
        return {};
    }
    auto used = detail::expand(input_, unpacked_, limits_);
    if (!used) return std::unexpected(used.error());
    input_.erase(input_.begin(), input_.begin() + *used);
    return {};
}
Result<void> FrameDecoder::feed(::cx::Bytes input) {
    if (finished_) return std::unexpected(Error{ErrorCode::stream_finished, {}, "Transport input is already finished"});
    const auto capacity = limits_.max_message_bytes + limits_.max_message_bytes / 4;
    if (capacity < limits_.max_message_bytes || input.size() > capacity || input_.size() > capacity - input.size())
        return std::unexpected(Error{ErrorCode::limit, {}, "Packed transport buffer exceeds its byte limit"});
    input_.insert(input_.end(), input.begin(), input.end());
    return expand_available();
}
Result<std::optional<::cx::Buffer>> FrameDecoder::next() {
    auto expanded = expand_available();
    if (!expanded) return std::unexpected(expanded.error());
    if (unpacked_.empty()) {
        if (finished_ && !input_.empty()) return std::unexpected(Error{ErrorCode::invalid_packed, {}, "Packed stream ends in an incomplete word or run"});
        return std::optional<::cx::Buffer>{};
    }
    auto parsed = detail::frame(unpacked_, limits_);
    if (!parsed) {
        if (parsed.error().kind == ErrorCode::truncated && !finished_) return std::optional<::cx::Buffer>{};
        return std::unexpected(parsed.error());
    }
    auto output = ::cx::Buffer::copy(::cx::Bytes(unpacked_).first(parsed->consumed));
    unpacked_.erase(unpacked_.begin(), unpacked_.begin() + parsed->consumed);
    return std::optional<::cx::Buffer>{std::move(output)};
}
Result<void> FrameDecoder::finish_input() {
    auto expanded = expand_available();
    if (!expanded) return std::unexpected(expanded.error());
    finished_ = true;
    if (packed_ && !input_.empty()) return std::unexpected(Error{ErrorCode::invalid_packed, {}, "Packed stream ends in an incomplete word or run"});
    // A partial final frame is reported by next(), after earlier complete messages are consumed.
    return {};
}
} // namespace cx::model::capnp::impl
