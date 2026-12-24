// SPDX-License-Identifier: Apache-2.0
#include "capnp_struct_list_builder.hpp"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>

namespace cx::model::capnp::dynamic {
namespace {
using namespace impl;

[[noreturn]] void fail(ErrorCode code, std::string message) {
    throw Error{code, "$", std::move(message)};
}

template<class T> T take(impl::Result<T> result) {
    if (!result) {
        const auto& e = result.error();
        throw Error{ErrorCode::wire_error, "$", std::string(e.message), e.kind};
    }
    return std::move(*result);
}
void take(impl::Result<void> result) {
    if (!result) {
        const auto& e = result.error();
        throw Error{ErrorCode::wire_error, "$", std::string(e.message), e.kind};
    }
}

// Read the wire representation to preserve pointer kinds, list element sizes,
// and the actual struct sizes while copying between independent arenas.
struct Frame {
    ::cx::Bytes bytes;
    std::vector<std::pair<std::size_t, std::size_t>> segments;
    const Options& options;
    std::uint64_t remaining;

    std::uint32_t u32(std::size_t pos) const {
        if (pos > bytes.size() || bytes.size() - pos < 4)
            fail(ErrorCode::wire_error, "Truncated segment table");
        std::uint32_t v = 0;
        for (unsigned i = 0; i < 4; ++i)
            v |= std::uint32_t(std::to_integer<unsigned char>(bytes[pos + i])) << (8 * i);
        return v;
    }
    Frame(::cx::Bytes input, const Options& opts)
        : bytes(input), options(opts), remaining(opts.wire.traversal_words) {
        if (bytes.size() > opts.wire.max_message_bytes)
            fail(ErrorCode::limit, "Message exceeds byte limit");
        const std::uint64_t n = std::uint64_t(u32(0)) + 1;
        if (n > opts.wire.max_segments || n > (bytes.size() - 4) / 4)
            fail(ErrorCode::wire_error, "Invalid segment count");
        const std::uint64_t header = ((n + 2) / 2) * 8;
        if (header > bytes.size()) fail(ErrorCode::wire_error, "Truncated segment table");
        std::size_t pos = static_cast<std::size_t>(header);
        for (std::size_t i = 0; i < n; ++i) {
            const auto words = u32(4 + i * 4);
            if (words > opts.wire.max_segment_words || words > (bytes.size() - pos) / 8)
                fail(ErrorCode::wire_error, "Invalid segment size");
            segments.emplace_back(pos, words);
            pos += std::size_t(words) * 8;
        }
        if (pos != bytes.size()) fail(ErrorCode::wire_error, "Trailing message bytes");
    }
    void range(std::size_t seg, std::uint64_t start, std::uint64_t count) const {
        if (seg >= segments.size() || start > segments[seg].second ||
            count > segments[seg].second - start)
            fail(ErrorCode::wire_error, "Object outside segment");
    }
    std::uint64_t word(std::size_t seg, std::uint64_t index) const {
        range(seg, index, 1);
        const auto pos = segments[seg].first + static_cast<std::size_t>(index) * 8;
        return std::uint64_t(u32(pos)) | (std::uint64_t(u32(pos + 4)) << 32);
    }
    void charge(std::uint64_t words, std::size_t depth) {
        if (depth > std::min(options.max_depth, options.wire.max_depth) || words > remaining)
            fail(ErrorCode::limit, "Traversal limit exceeded");
        remaining -= words;
    }
    struct Pointer {
        std::uint64_t tag = 0;
        std::size_t segment = 0;
        std::uint64_t target = 0;
    };
    Pointer resolve(std::size_t seg, std::uint64_t pos) {
        auto tag = word(seg, pos);
        if (!tag) return {};
        if ((tag & 3) == 2) {
            const auto landing_seg = std::size_t(tag >> 32);
            const auto landing = (tag >> 3) & 0x1fffffff;
            if (tag & 4) {
                const auto far = word(landing_seg, landing);
                const auto shape = word(landing_seg, landing + 1);
                if ((far & 7) != 2 || ((shape & 3) != 0 && (shape & 3) != 1))
                    fail(ErrorCode::wire_error, "Invalid double-far landing pad");
                const auto target_seg = std::size_t(far >> 32);
                const auto target = (far >> 3) & 0x1fffffff;
                range(target_seg, target, 0);
                return {shape, target_seg, target};
            }
            seg = landing_seg;
            pos = landing;
            tag = word(seg, pos);
            if (!tag || (tag & 3) == 2)
                fail(ErrorCode::wire_error, "Invalid far landing pad");
        }
        if ((tag & 3) > 1) fail(ErrorCode::wire_error, "Unsupported pointer kind");
        const auto offset = static_cast<std::int32_t>(static_cast<std::uint32_t>(tag)) >> 2;
        const auto target = static_cast<std::int64_t>(pos) + 1 + offset;
        if (target < 0) fail(ErrorCode::wire_error, "Negative pointer target");
        range(seg, static_cast<std::uint64_t>(target), 0);
        return {tag, seg, static_cast<std::uint64_t>(target)};
    }
    void copy_struct(const Pointer& p, StructBuilder& out, std::size_t depth) {
        const auto data = (p.tag >> 32) & 0xffff;
        const auto pointers = (p.tag >> 48) & 0xffff;
        range(p.segment, p.target, data + pointers);
        charge(data + pointers + 1, depth);
        for (std::uint64_t i = 0; i < data; ++i)
            take(out.set_scalar<std::uint64_t>(i * 64, word(p.segment, p.target + i)));
        for (std::uint64_t i = 0; i < pointers; ++i) {
            auto dst = take(out.pointer(static_cast<std::size_t>(i)));
            copy_pointer(resolve(p.segment, p.target + data + i), dst, depth + 1);
        }
    }
    template<class T> void copy_scalars(const Pointer& p, ListBuilder& out, std::size_t count) {
        constexpr unsigned width = impl::detail::width<T>;
        for (std::size_t i = 0; i < count; ++i) {
            const auto bit = std::uint64_t(i) * width;
            auto raw = word(p.segment, p.target + bit / 64) >> (bit % 64);
            take(out.set_scalar<T>(i, impl::detail::from_bits<T>(raw)));
        }
    }
    void copy_pointer(const Pointer& p, PointerBuilder& out, std::size_t depth) {
        if (!p.tag) return;
        if ((p.tag & 3) == 0) {
            StructLayout layout{static_cast<std::uint16_t>(p.tag >> 32),
                                static_cast<std::uint16_t>(p.tag >> 48)};
            auto dst = take(out.init_struct(layout));
            copy_struct(p, dst, depth);
            return;
        }
        const auto kind = static_cast<ElementSize>((p.tag >> 32) & 7);
        const auto count = static_cast<std::size_t>(p.tag >> 35);
        if (kind == ElementSize::composite) {
            range(p.segment, p.target, std::uint64_t(count) + 1);
            const auto tag = word(p.segment, p.target);
            if ((tag & 3) != 0) fail(ErrorCode::wire_error, "Invalid composite tag");
            const auto elements = (tag >> 2) & 0x3fffffff;
            if (elements > options.wire.max_list_elements)
                fail(ErrorCode::limit, "List element limit exceeded");
            StructLayout layout{static_cast<std::uint16_t>(tag >> 32),
                                static_cast<std::uint16_t>(tag >> 48)};
            const auto stride = std::uint64_t(layout.data_words) + layout.pointer_count;
            if (elements * stride > count) fail(ErrorCode::wire_error, "Invalid composite size");
            charge(std::uint64_t(count) + 1, depth);
            auto dst = take(out.init_struct_list(layout, static_cast<std::size_t>(elements)));
            for (std::size_t i = 0; i < elements; ++i) {
                auto entry = take(dst.structure(i));
                Pointer item{tag, p.segment, p.target + 1 + i * stride};
                copy_struct(item, entry, depth + 1);
            }
            return;
        }
        if (count > options.wire.max_list_elements)
            fail(ErrorCode::limit, "List element limit exceeded");
        constexpr unsigned widths[] = {0, 1, 8, 16, 32, 64, 64};
        const auto width = widths[static_cast<unsigned>(kind)];
        const auto words = (std::uint64_t(count) * width + 63) / 64;
        range(p.segment, p.target, words);
        charge(words + 1, depth);
        auto dst = take(out.init_list(kind, count));
        switch (kind) {
        case ElementSize::empty: break;
        case ElementSize::bit: copy_scalars<bool>(p, dst, count); break;
        case ElementSize::byte: copy_scalars<std::uint8_t>(p, dst, count); break;
        case ElementSize::two_bytes: copy_scalars<std::uint16_t>(p, dst, count); break;
        case ElementSize::four_bytes: copy_scalars<std::uint32_t>(p, dst, count); break;
        case ElementSize::eight_bytes: copy_scalars<std::uint64_t>(p, dst, count); break;
        case ElementSize::pointer:
            for (std::size_t i = 0; i < count; ++i) {
                auto child = take(dst.pointer(i));
                copy_pointer(resolve(p.segment, p.target + i), child, depth + 1);
            }
            break;
        case ElementSize::composite: break;
        }
    }
    Pointer root(StructLayout layout) {
        auto p = resolve(0, 0);
        if (!p.tag || (p.tag & 3) != 0)
            fail(ErrorCode::invalid_layout, "Message root is not a struct");
        const StructLayout actual{static_cast<std::uint16_t>(p.tag >> 32),
                                  static_cast<std::uint16_t>(p.tag >> 48)};
        if (actual != layout) fail(ErrorCode::invalid_layout, "Struct layout does not match");
        return p;
    }
};
} // namespace

StructListBuilder::StructListBuilder(impl::StructLayout layout, Options options)
    : layout_(layout), options_(options) {}

Result<void> StructListBuilder::append(const ::cx::json::value& value,
                                      const schema::LayoutDocument& schema,
                                      std::string_view root_name) {
    auto message = encode(value, schema, root_name, options_);
    if (!message) return std::unexpected(message.error());
    return append_message(message->bytes());
}

Result<void> StructListBuilder::append_message(::cx::Bytes message) {
    try {
        if (values_.size() >= options_.wire.max_list_elements || values_.size() >= options_.max_values)
            fail(ErrorCode::limit, "List element limit exceeded");
        Frame frame(message, options_);
        auto root = frame.root(layout_);
        frame.range(root.segment, root.target, std::uint64_t(layout_.data_words) + layout_.pointer_count);
        values_.emplace_back(message.begin(), message.end());
        return {};
    } catch (const Error& e) { return std::unexpected(e); }
}

Result<::cx::Buffer> StructListBuilder::finish() const {
    try {
        impl::Builder builder(options_.wire, options_.preferred_segment_words);
        auto list = take(builder.root().init_struct_list(layout_, values_.size()));
        for (std::size_t i = 0; i < values_.size(); ++i) {
            Frame frame(::cx::Bytes(values_[i].data(), values_[i].size()), options_);
            auto root = frame.root(layout_);
            auto entry = take(list.structure(i));
            frame.copy_struct(root, entry, 0);
        }
        return take(builder.finish());
    } catch (const Error& e) { return std::unexpected(e); }
}
} // namespace cx::model::capnp::dynamic
