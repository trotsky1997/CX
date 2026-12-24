// SPDX-License-Identifier: Apache-2.0
#include "capnp_rpc_content_copy.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <utility>

namespace cx::model::capnp::rpc::standard {
namespace {
using wire::ElementSize;
using wire::Error;
using wire::ErrorCode;
using wire::Limits;
using wire::ListBuilder;
using wire::ListReader;
using wire::PointerBuilder;
using wire::PointerReader;
using wire::Position;
using wire::Result;
using wire::StructBuilder;
using wire::StructReader;

struct Budget {
    const Limits& limits;
    std::uint64_t words_left;
    std::size_t elements_left;

    bool depth(std::size_t current_depth) const noexcept {
        return current_depth <= limits.max_depth;
    }

    Result<void> words(std::uint64_t count, Position position) noexcept {
        if (count > words_left) {
            return std::unexpected(Error{ErrorCode::limit, position,
                "RPC content copy traversal word limit exceeded"});
        }
        words_left -= count;
        return {};
    }

    Result<void> elements(std::uint64_t count, Position position) noexcept {
        if (count > elements_left) {
            return std::unexpected(Error{ErrorCode::limit, position,
                "RPC content copy list element limit exceeded"});
        }
        elements_left -= static_cast<std::size_t>(count);
        return {};
    }
};

std::optional<std::uint64_t> non_composite_list_words(ElementSize element, std::uint64_t count) noexcept {
    if (count == 0) return 1;
    switch (element) {
        case ElementSize::empty:
            return 1;
        case ElementSize::bit:
            return std::max<std::uint64_t>(1, (count / 64) + ((count % 64) != 0 ? 1 : 0));
        case ElementSize::byte:
            return std::max<std::uint64_t>(1, (count / 8) + ((count % 8) != 0 ? 1 : 0));
        case ElementSize::two_bytes:
            return std::max<std::uint64_t>(1, (count / 4) + ((count % 4) != 0 ? 1 : 0));
        case ElementSize::four_bytes:
            return std::max<std::uint64_t>(1, (count / 2) + ((count % 2) != 0 ? 1 : 0));
        case ElementSize::eight_bytes:
        case ElementSize::pointer:
            return count;
        case ElementSize::composite:
            return std::nullopt;
    }
    return std::nullopt;
}

Result<void> copy_pointer(PointerReader source, PointerBuilder target,
                          std::size_t capability_count, Budget& budget, std::size_t depth);

Result<void> copy_struct_fields(StructReader source, StructBuilder target,
                                std::size_t capability_count, Budget& budget, std::size_t depth) {
    const auto layout = source.layout();
    for (std::uint64_t word = 0; word < layout.data_words; ++word) {
        auto value = source.scalar<std::uint64_t>(word * 64);
        if (!value) return std::unexpected(value.error());
        auto stored = target.set_scalar<std::uint64_t>(word * 64, *value);
        if (!stored) return std::unexpected(stored.error());
    }
    for (std::size_t index = 0; index < layout.pointer_count; ++index) {
        auto destination = target.pointer(index);
        if (!destination) return std::unexpected(destination.error());
        auto copied = copy_pointer(source.pointer(index), *destination, capability_count, budget, depth + 1);
        if (!copied) return std::unexpected(copied.error());
    }
    return {};
}

Result<void> copy_struct(StructReader source, PointerBuilder target,
                         std::size_t capability_count, Budget& budget, std::size_t depth) {
    const auto layout = source.layout();
    const auto position = source.position();
    const std::uint64_t struct_words = std::max<std::uint64_t>(
        1, static_cast<std::uint64_t>(layout.data_words) + layout.pointer_count);
    auto charged = budget.words(struct_words, position);
    if (!charged) return std::unexpected(charged.error());

    auto destination = target.init_struct(layout);
    if (!destination) return std::unexpected(destination.error());
    return copy_struct_fields(source, *destination, capability_count, budget, depth);
}

template<class T>
Result<void> copy_scalar_list(ListReader source, ListBuilder& target, std::uint64_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        auto value = source.scalar<T>(i);
        if (!value) return std::unexpected(value.error());
        auto stored = target.set_scalar<T>(i, *value);
        if (!stored) return std::unexpected(stored.error());
    }
    return {};
}

Result<void> copy_list(ListReader source, PointerBuilder target,
                       std::size_t capability_count, Budget& budget, std::size_t depth) {
    const auto count = source.size();
    const auto position = source.position();
    auto charged_elements = budget.elements(count, position);
    if (!charged_elements) return std::unexpected(charged_elements.error());

    const auto element = source.element_size();
    if (element == ElementSize::composite) {
        auto charged_tag = budget.words(1, position);
        if (!charged_tag) return std::unexpected(charged_tag.error());
        if (count == 0) {
            auto output = target.init_struct_list(source.structure_layout(), 0);
            if (!output) return std::unexpected(output.error());
            return {};
        }
        auto first = source.structure(0);
        if (!first) return std::unexpected(first.error());
        const auto layout = first->layout();
        const std::uint64_t per_element_words =
            static_cast<std::uint64_t>(layout.data_words) + layout.pointer_count;
        if (per_element_words > 0) {
            if (count > budget.words_left / per_element_words) {
                return std::unexpected(Error{ErrorCode::limit, position,
                    "RPC content copy traversal word limit exceeded"});
            }
            auto charged_words = budget.words(count * per_element_words, position);
            if (!charged_words) return std::unexpected(charged_words.error());
        }
        auto output = target.init_struct_list(layout, static_cast<std::size_t>(count));
        if (!output) return std::unexpected(output.error());
        for (std::size_t index = 0; index < count; ++index) {
            auto item = source.structure(index);
            if (!item) return std::unexpected(item.error());
            if (!(item->layout() == layout)) {
                return std::unexpected(Error{ErrorCode::invalid_layout, item->position(),
                    "Composite list element layouts differ"});
            }
            auto destination = output->structure(index);
            if (!destination) return std::unexpected(destination.error());
            auto copied = copy_struct_fields(*item, *destination, capability_count, budget, depth);
            if (!copied) return std::unexpected(copied.error());
        }
        return {};
    }

    const auto words_needed = non_composite_list_words(element, count);
    if (!words_needed) {
        return std::unexpected(Error{ErrorCode::invalid_layout, position,
            "Unsupported list element size"});
    }
    auto charged_words = budget.words(*words_needed, position);
    if (!charged_words) return std::unexpected(charged_words.error());

    auto output = target.init_list(element, static_cast<std::size_t>(count));
    if (!output) return std::unexpected(output.error());
    switch (element) {
        case ElementSize::empty:
            return {};
        case ElementSize::bit:
            return copy_scalar_list<bool>(source, *output, count);
        case ElementSize::byte:
            return copy_scalar_list<std::uint8_t>(source, *output, count);
        case ElementSize::two_bytes:
            return copy_scalar_list<std::uint16_t>(source, *output, count);
        case ElementSize::four_bytes:
            return copy_scalar_list<std::uint32_t>(source, *output, count);
        case ElementSize::eight_bytes:
            return copy_scalar_list<std::uint64_t>(source, *output, count);
        case ElementSize::pointer:
            for (std::size_t index = 0; index < count; ++index) {
                auto item = source.pointer(index);
                if (!item) return std::unexpected(item.error());
                auto destination = output->pointer(index);
                if (!destination) return std::unexpected(destination.error());
                auto copied = copy_pointer(*item, *destination, capability_count, budget, depth + 1);
                if (!copied) return std::unexpected(copied.error());
            }
            return {};
        case ElementSize::composite:
            break;
    }
    return std::unexpected(Error{ErrorCode::invalid_layout, position,
        "Unsupported list element size"});
}

Result<void> copy_pointer(PointerReader source, PointerBuilder target,
                          std::size_t capability_count, Budget& budget, std::size_t depth) {
    if (source.is_null()) return target.clear();
    if (!budget.depth(depth)) {
        return std::unexpected(Error{ErrorCode::limit, source.position(),
            "RPC content copy depth limit exceeded"});
    }

    auto as_struct = source.as_struct();
    if (as_struct) {
        return copy_struct(*as_struct, target, capability_count, budget, depth);
    }
    if (as_struct.error().kind != ErrorCode::wrong_kind &&
        as_struct.error().kind != ErrorCode::unsupported_capability) {
        return std::unexpected(as_struct.error());
    }

    auto as_list = source.as_list();
    if (as_list) {
        return copy_list(*as_list, target, capability_count, budget, depth);
    }
    if (as_list.error().kind != ErrorCode::wrong_kind &&
        as_list.error().kind != ErrorCode::unsupported_capability) {
        return std::unexpected(as_list.error());
    }

    auto cap = source.capability_index();
    if (!cap) return std::unexpected(cap.error());
    auto charged = budget.words(1, source.position());
    if (!charged) return std::unexpected(charged.error());
    if (static_cast<std::uint64_t>(*cap) >= static_cast<std::uint64_t>(capability_count)) {
        return std::unexpected(Error{ErrorCode::out_of_bounds, source.position(),
            "Capability index exceeds capability_count"});
    }
    return target.set_capability_index(*cap);
}
} // namespace

wire::Result<void> copy_rpc_content(wire::PointerReader source, wire::PointerBuilder target,
                                    std::size_t capability_count, wire::Limits limits) {
    Budget budget{limits, limits.traversal_words, limits.max_list_elements};
    return copy_pointer(std::move(source), std::move(target), capability_count, budget, 0);
}
} // namespace cx::model::capnp::rpc::standard
