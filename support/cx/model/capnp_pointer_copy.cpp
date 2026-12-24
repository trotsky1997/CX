// SPDX-License-Identifier: Apache-2.0
#include "capnp_pointer_copy.hpp"

#include <cstddef>
#include <cstdint>
#include <utility>

namespace cx::model::capnp::pointer_copy_impl {
namespace {
using wire::ElementSize;
using wire::Error;
using wire::ErrorCode;
using wire::ListReader;
using wire::PointerBuilder;
using wire::PointerReader;
using wire::StructBuilder;
using wire::StructLayout;
using wire::StructReader;

struct Budget {
    const wire::Limits& limits;
    std::uint64_t words_left;
    std::size_t elements_left;

    bool depth(std::size_t depth, wire::Position position) const {
        return depth <= limits.max_depth;
    }

    wire::Result<void> words(std::uint64_t count, wire::Position position) {
        if (count > words_left)
            return std::unexpected(Error{ErrorCode::limit, position,
                "Pointer copy traversal word limit exceeded"});
        words_left -= count;
        return {};
    }

    wire::Result<void> elements(std::uint64_t count, wire::Position position) {
        if (count > elements_left)
            return std::unexpected(Error{ErrorCode::limit, position,
                "Pointer copy list element limit exceeded"});
        elements_left -= static_cast<std::size_t>(count);
        return {};
    }
};

wire::Result<void> copy_pointer(PointerReader source, PointerBuilder target,
                                Budget& budget, std::size_t depth);

wire::Result<void> copy_struct(StructReader source, StructBuilder target,
                               Budget& budget, std::size_t depth) {
    const auto layout = source.layout();
    const auto position = source.position();
    auto charged = budget.words(layout.data_words, position);
    if (!charged) return std::unexpected(charged.error());

    for (std::uint64_t word = 0; word < layout.data_words; ++word) {
        auto value = source.scalar<std::uint64_t>(word * 64);
        if (!value) return std::unexpected(value.error());
        auto stored = target.set_scalar<std::uint64_t>(word * 64, *value);
        if (!stored) return std::unexpected(stored.error());
    }

    for (std::size_t index = 0; index < layout.pointer_count; ++index) {
        auto destination = target.pointer(index);
        if (!destination) return std::unexpected(destination.error());
        auto copied = copy_pointer(source.pointer(index), *destination, budget, depth + 1);
        if (!copied) return std::unexpected(copied.error());
    }
    return {};
}

wire::Result<void> copy_list(ListReader source, PointerBuilder target,
                             Budget& budget, std::size_t depth) {
    const auto count = source.size();
    const auto position = source.position();
    auto charged_elements = budget.elements(count, position);
    if (!charged_elements) return std::unexpected(charged_elements.error());

    const auto element = source.element_size();
    if (element == ElementSize::composite) {
        if (count == 0) {
            auto output = target.init_struct_list(source.structure_layout(), 0);
            if (!output) return std::unexpected(output.error());
            return {};
        }
        auto first = source.structure(0);
        if (!first) return std::unexpected(first.error());
        const auto layout = first->layout();
        auto charged_words = budget.words(static_cast<std::uint64_t>(count) * layout.data_words,
                                          position);
        if (!charged_words) return std::unexpected(charged_words.error());
        auto output = target.init_struct_list(layout, static_cast<std::size_t>(count));
        if (!output) return std::unexpected(output.error());
        for (std::size_t index = 0; index < count; ++index) {
            auto item = source.structure(index);
            if (!item) return std::unexpected(item.error());
            if (!(item->layout() == layout))
                return std::unexpected(Error{ErrorCode::invalid_layout, item->position(),
                    "Composite list element layouts differ"});
            auto destination = output->structure(index);
            if (!destination) return std::unexpected(destination.error());
            // The composite list's struct data words have already been charged.
            // Copy pointer fields and data words here without charging them twice.
            for (std::uint64_t word = 0; word < layout.data_words; ++word) {
                auto value = item->scalar<std::uint64_t>(word * 64);
                if (!value) return std::unexpected(value.error());
                auto stored = destination->set_scalar<std::uint64_t>(word * 64, *value);
                if (!stored) return std::unexpected(stored.error());
            }
            for (std::size_t pointer_index = 0; pointer_index < layout.pointer_count; ++pointer_index) {
                auto pointer = destination->pointer(pointer_index);
                if (!pointer) return std::unexpected(pointer.error());
                auto copied = copy_pointer(item->pointer(pointer_index), *pointer, budget, depth + 1);
                if (!copied) return std::unexpected(copied.error());
            }
        }
        return {};
    }

    if (element == ElementSize::pointer) {
        auto output = target.init_list(element, static_cast<std::size_t>(count));
        if (!output) return std::unexpected(output.error());
        for (std::size_t index = 0; index < count; ++index) {
            auto item = source.pointer(index);
            if (!item) return std::unexpected(item.error());
            auto destination = output->pointer(index);
            if (!destination) return std::unexpected(destination.error());
            auto copied = copy_pointer(*item, *destination, budget, depth + 1);
            if (!copied) return std::unexpected(copied.error());
        }
        return {};
    }

    auto output = target.init_list(element, static_cast<std::size_t>(count));
    if (!output) return std::unexpected(output.error());
    switch (element) {
        case ElementSize::empty:
            return {};
        case ElementSize::bit:
            for (std::size_t i = 0; i < count; ++i) {
                auto value = source.scalar<bool>(i);
                if (!value) return std::unexpected(value.error());
                auto stored = output->set_scalar<bool>(i, *value);
                if (!stored) return std::unexpected(stored.error());
            }
            return {};
        case ElementSize::byte:
            for (std::size_t i = 0; i < count; ++i) {
                auto value = source.scalar<std::uint8_t>(i);
                if (!value) return std::unexpected(value.error());
                auto stored = output->set_scalar<std::uint8_t>(i, *value);
                if (!stored) return std::unexpected(stored.error());
            }
            return {};
        case ElementSize::two_bytes:
            for (std::size_t i = 0; i < count; ++i) {
                auto value = source.scalar<std::uint16_t>(i);
                if (!value) return std::unexpected(value.error());
                auto stored = output->set_scalar<std::uint16_t>(i, *value);
                if (!stored) return std::unexpected(stored.error());
            }
            return {};
        case ElementSize::four_bytes:
            for (std::size_t i = 0; i < count; ++i) {
                auto value = source.scalar<std::uint32_t>(i);
                if (!value) return std::unexpected(value.error());
                auto stored = output->set_scalar<std::uint32_t>(i, *value);
                if (!stored) return std::unexpected(stored.error());
            }
            return {};
        case ElementSize::eight_bytes:
            for (std::size_t i = 0; i < count; ++i) {
                auto value = source.scalar<std::uint64_t>(i);
                if (!value) return std::unexpected(value.error());
                auto stored = output->set_scalar<std::uint64_t>(i, *value);
                if (!stored) return std::unexpected(stored.error());
            }
            return {};
        case ElementSize::pointer:
        case ElementSize::composite:
            break;
    }
    return std::unexpected(Error{ErrorCode::invalid_layout, position,
        "Unsupported list element representation"});
}

wire::Result<void> copy_pointer(PointerReader source, PointerBuilder target,
                                Budget& budget, std::size_t depth) {
    const auto position = source.position();
    if (!budget.depth(depth, position))
        return std::unexpected(Error{ErrorCode::limit, position,
            "Pointer copy depth limit exceeded"});
    if (source.is_null()) return target.clear();

    auto structure = source.as_struct();
    if (structure) {
        auto output = target.init_struct(structure->layout());
        if (!output) return std::unexpected(output.error());
        return copy_struct(*structure, *output, budget, depth);
    }

    auto list = source.as_list();
    if (list) return copy_list(*list, target, budget, depth);

    // Keep the reader's native failure, including unsupported capability errors.
    // as_struct() and as_list() are the only public kind probes in this API.
    if (structure.error().kind == ErrorCode::unsupported_capability)
        return std::unexpected(structure.error());
    return std::unexpected(list.error());
}
} // namespace

wire::Result<::cx::Buffer> copy(wire::PointerReader source, wire::Limits limits) {
    wire::Builder builder(limits);
    Budget budget{limits, limits.traversal_words, limits.max_list_elements};
    auto copied = copy_pointer(source, builder.root(), budget, 0);
    if (!copied) return std::unexpected(copied.error());
    return builder.finish();
}

} // namespace cx::model::capnp::pointer_copy_impl
