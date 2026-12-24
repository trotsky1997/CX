// SPDX-License-Identifier: Apache-2.0
#include "capnp_dynamic_write.hpp"
#include "capnp_dynamic_union_selection.hpp"
#include <bit>
#include <limits>
#include <unordered_set>

namespace cx::model::capnp::dynamic {
namespace {
using V = detail::Value;
using W = schema::WireType;
using S = schema::FieldStorage;
using R = Result<void>;

struct Writer {
    const schema::LayoutDocument& layout;
    Options options;
    std::size_t values = 0;

    static std::unexpected<Error> fail(ErrorCode code, const std::string& path,
                                       std::string message) {
        return std::unexpected(Error{code, path, std::move(message)});
    }
    template<class T> static Result<T> wire(impl::Result<T> result, const std::string& path) {
        if (!result) {
            const auto& e = result.error();
            return std::unexpected(Error{ErrorCode::wire_error, path, std::string(e.message), e.kind});
        }
        if constexpr (std::is_void_v<T>) return {};
        else return std::move(*result);
    }
    R enter(const std::string& path, std::size_t depth) {
        if (depth > std::min(options.max_depth, options.wire.max_depth) || values >= options.max_values)
            return fail(ErrorCode::limit, path, "Value or nesting limit exceeded");
        ++values;
        return {};
    }
    const schema::StructureLayout* structure(std::string_view name) const {
        const schema::StructureLayout* result = nullptr;
        for (const auto& s : layout.structures) if (s.name == name) {
            if (result) return nullptr;
            result = &s;
        }
        return result;
    }
    const schema::EnumerationLayout* enumeration(std::string_view name) const {
        const schema::EnumerationLayout* result = nullptr;
        for (const auto& e : layout.enumerations) if (e.name == name) {
            if (result) return nullptr;
            result = &e;
        }
        return result;
    }
    R check_layout(const schema::StructureLayout& s, const std::string& path) const {
        const auto bits = std::uint64_t(s.sections.data_words) * 64;
        if (s.discriminant_bit_offset && (*s.discriminant_bit_offset > bits ||
            16 > bits - *s.discriminant_bit_offset || *s.discriminant_bit_offset % 16))
            return fail(ErrorCode::invalid_layout, path, "Invalid union discriminant offset");
        std::unordered_set<std::string_view> names;
        std::unordered_set<std::uint16_t> ordinals, tags;
        struct Slot { bool pointer; std::uint64_t begin, end; std::optional<std::uint16_t> tag; };
        std::vector<Slot> slots;
        for (const auto& f : s.fields) {
            auto p = detail::member_path(path, f.name);
            if (!names.insert(f.name).second || !ordinals.insert(f.ordinal).second)
                return fail(ErrorCode::invalid_layout, p, "Duplicate field name or ordinal");
            if (f.discriminant && (!s.discriminant_bit_offset || !tags.insert(*f.discriminant).second))
                return fail(ErrorCode::invalid_layout, p, "Invalid or duplicate union tag");
            const bool pointer = f.type.is_pointer();
            const unsigned width = f.type.data_bits();
            if (pointer != (f.storage == S::pointer) ||
                (!pointer && width && f.storage != S::data) ||
                (!pointer && !width && f.storage != S::none))
                return fail(ErrorCode::invalid_layout, p, "Field storage does not match its type");
            if (pointer && f.pointer_index >= s.sections.pointer_count)
                return fail(ErrorCode::invalid_layout, p, "Pointer index exceeds section");
            if (!pointer && width && (f.bit_offset > bits || width > bits - f.bit_offset || f.bit_offset % width))
                return fail(ErrorCode::invalid_layout, p, "Invalid scalar bit offset");
            if (!pointer && width && s.discriminant_bit_offset &&
                f.bit_offset < *s.discriminant_bit_offset + 16 && *s.discriminant_bit_offset < f.bit_offset + width)
                return fail(ErrorCode::invalid_layout, p, "Field overlaps union discriminant");
            if (!pointer && !width) continue;
            Slot current{pointer, pointer ? f.pointer_index : f.bit_offset,
                         pointer ? std::uint64_t(f.pointer_index) + 1 : f.bit_offset + width, f.discriminant};
            for (const auto& previous : slots) {
                if (previous.pointer != current.pointer || previous.end <= current.begin || current.end <= previous.begin) continue;
                if (previous.tag && current.tag && previous.tag != current.tag) continue;
                return fail(ErrorCode::invalid_layout, p, "Fields overlap outside distinct union arms");
            }
            slots.push_back(current);
        }
        return {};
    }
    Result<std::uint64_t> scalar(const V& v, const schema::ResolvedType& t,
                                 const std::string& path) const {
        if (t.kind == W::boolean) {
            if (auto b = std::get_if<bool>(&v.data)) return std::uint64_t(*b);
            return fail(ErrorCode::type_mismatch, path, "Expected Boolean");
        }
        if (t.kind == W::enumeration) {
            const auto* e = enumeration(t.declaration);
            if (!e) return fail(ErrorCode::invalid_layout, path, "Enumeration declaration is missing or ambiguous");
            if (auto name = std::get_if<std::string>(&v.data)) {
                for (const auto& item : e->enumerators) if (item.name == *name) return std::uint64_t(item.ordinal);
                return fail(ErrorCode::unknown_enum, path, "Unknown enumerator name");
            }
        }
        const unsigned width = t.data_bits();
        if (t.kind == W::float32 || t.kind == W::float64) {
            double number;
            if (auto d = std::get_if<double>(&v.data)) number = *d;
            else if (auto i = std::get_if<std::int64_t>(&v.data)) number = static_cast<double>(*i);
            else if (auto u = std::get_if<std::uint64_t>(&v.data)) number = static_cast<double>(*u);
            else return fail(ErrorCode::type_mismatch, path, "Expected number");
            if (!std::isfinite(number)) return fail(ErrorCode::out_of_range, path, "JSON number must be finite");
            if (t.kind == W::float32) {
                if (std::abs(number) > std::numeric_limits<float>::max())
                    return fail(ErrorCode::out_of_range, path, "Float32 overflow");
                return std::uint64_t(std::bit_cast<std::uint32_t>(static_cast<float>(number)));
            }
            return std::bit_cast<std::uint64_t>(number);
        }
        const bool signed_type = t.kind == W::int8 || t.kind == W::int16 ||
                                 t.kind == W::int32 || t.kind == W::int64;
        if (width == 0 || width > 64) return fail(ErrorCode::invalid_layout, path, "Invalid scalar width");
        const auto mask = width == 64 ? UINT64_MAX : (std::uint64_t(1) << width) - 1;
        if (auto i = std::get_if<std::int64_t>(&v.data)) {
            if (signed_type) {
                if (width < 64) {
                    const auto bound = std::int64_t(1) << (width - 1);
                    if (*i < -bound || *i >= bound) return fail(ErrorCode::out_of_range, path, "Signed integer overflow");
                }
            } else if (*i < 0 || std::uint64_t(*i) > mask) {
                return fail(ErrorCode::out_of_range, path, "Unsigned integer overflow");
            }
            return std::uint64_t(*i) & mask;
        }
        if (auto u = std::get_if<std::uint64_t>(&v.data)) {
            const auto max = signed_type ? mask >> 1 : mask;
            if (*u > max) return fail(ErrorCode::out_of_range, path, "Integer overflow");
            return *u;
        }
        return fail(ErrorCode::type_mismatch, path, "Expected integer");
    }
    template<class Target> R put_scalar(Target& target, std::uint64_t offset, unsigned width,
                                        std::uint64_t bits, std::uint64_t def, const std::string& path) {
        switch (width) {
        case 1: return wire(target.template set_scalar<bool>(offset, (bits & 1) != 0, (def & 1) != 0), path);
        case 8: return wire(target.template set_scalar<std::uint8_t>(offset, std::uint8_t(bits), std::uint8_t(def)), path);
        case 16: return wire(target.template set_scalar<std::uint16_t>(offset, std::uint16_t(bits), std::uint16_t(def)), path);
        case 32: return wire(target.template set_scalar<std::uint32_t>(offset, std::uint32_t(bits), std::uint32_t(def)), path);
        case 64: return wire(target.template set_scalar<std::uint64_t>(offset, bits, def), path);
        default: return fail(ErrorCode::invalid_layout, path, "Unsupported scalar width");
        }
    }
    R list_scalar(impl::ListBuilder& list, std::size_t i, const V& value,
                  const schema::ResolvedType& t, const std::string& path) {
        auto b = scalar(value, t, path);
        if (!b) return std::unexpected(b.error());
        switch (t.data_bits()) {
        case 1: return wire(list.set_scalar<bool>(i, (*b & 1) != 0), path);
        case 8: return wire(list.set_scalar<std::uint8_t>(i, std::uint8_t(*b)), path);
        case 16: return wire(list.set_scalar<std::uint16_t>(i, std::uint16_t(*b)), path);
        case 32: return wire(list.set_scalar<std::uint32_t>(i, std::uint32_t(*b)), path);
        case 64: return wire(list.set_scalar<std::uint64_t>(i, *b), path);
        default: return fail(ErrorCode::invalid_layout, path, "Unsupported list scalar width");
        }
    }
    R record(const V& value, const schema::StructureLayout& s, impl::StructBuilder target,
             const std::string& path, std::size_t depth) {
        auto valid = check_layout(s, path);
        if (!valid) return valid;
        const auto* obj = std::get_if<V::Object>(&value.data);
        if (!obj) return fail(ErrorCode::type_mismatch, path, "Expected object");
        std::unordered_set<std::string_view> seen;
        bool union_written = false;
        for (const auto& [key, item] : *obj) {
            const auto p = detail::member_path(path, key);
            if (!seen.insert(key).second) return fail(ErrorCode::duplicate_field, p, "Duplicate field");
            auto it = std::find_if(s.fields.begin(), s.fields.end(), [&](const auto& f) { return f.name == key; });
            if (it == s.fields.end()) return fail(ErrorCode::unknown_field, p, "Unknown field");
            const auto& f = *it;
            if (f.discriminant) {
                if (union_written) return fail(ErrorCode::conflicting_union, p, "Multiple union arms supplied");
                union_written = true;
                auto selected = resolve_union_member(s, key, path);
                if (!selected) return std::unexpected(selected.error());
                auto tag = wire(target.set_scalar<std::uint16_t>(selected->discriminant_bit_offset,
                                                                selected->discriminant), p);
                if (!tag) return tag;
            }
            auto count = enter(p, depth + 1);
            if (!count) return count;
            if (f.type.kind == W::void_) {
                if (!std::holds_alternative<std::nullptr_t>(item.data))
                    return fail(ErrorCode::type_mismatch, p, "Void requires null");
            } else if (f.storage == S::data) {
                auto bits = scalar(item, f.type, p);
                if (!bits) return std::unexpected(bits.error());
                auto result = put_scalar(target, f.bit_offset, f.type.data_bits(), *bits, f.default_value.bits, p);
                if (!result) return result;
            } else if (f.storage == S::pointer) {
                auto slot = wire(target.pointer(f.pointer_index), p);
                if (!slot) return std::unexpected(slot.error());
                auto result = pointer(item, f.type, *slot, p, depth + 1);
                if (!result) return result;
            } else return fail(ErrorCode::invalid_layout, p, "Field has no writable storage");
        }
        return {};
    }
    static impl::ElementSize element_size(unsigned width) {
        switch (width) {
        case 1: return impl::ElementSize::bit;
        case 8: return impl::ElementSize::byte;
        case 16: return impl::ElementSize::two_bytes;
        case 32: return impl::ElementSize::four_bytes;
        case 64: return impl::ElementSize::eight_bytes;
        default: return impl::ElementSize::empty;
        }
    }
    R list(const V& value, const schema::ResolvedType& t, impl::PointerBuilder target,
           const std::string& path, std::size_t depth) {
        const auto* a = std::get_if<V::Array>(&value.data);
        if (!a) return fail(ErrorCode::type_mismatch, path, "Expected array");
        if (t.arguments.size() != 1) return fail(ErrorCode::invalid_layout, path, "List requires one element type");
        if (a->size() > options.wire.max_list_elements) return fail(ErrorCode::limit, path, "List element limit exceeded");
        const auto& e = t.arguments.front();
        const schema::StructureLayout* st = nullptr;
        Result<impl::ListBuilder> list = std::unexpected(Error{ErrorCode::invalid_layout, path, "Invalid list type"});
        if (e.kind == W::structure) {
            st = structure(e.declaration);
            if (!st) return fail(ErrorCode::invalid_layout, path, "Structure declaration is missing or ambiguous");
            auto valid = check_layout(*st, path);
            if (!valid) return valid;
            list = wire(target.init_struct_list(st->sections, a->size()), path);
        } else {
            auto size = e.is_pointer() ? impl::ElementSize::pointer : element_size(e.data_bits());
            if (size == impl::ElementSize::empty && e.kind != W::void_)
                return fail(ErrorCode::invalid_layout, path, "Unsupported list element type");
            list = wire(target.init_list(size, a->size()), path);
        }
        if (!list) return std::unexpected(list.error());
        for (std::size_t i = 0; i < a->size(); ++i) {
            auto p = detail::index_path(path, i);
            auto count = enter(p, depth + 1);
            if (!count) return count;
            R result;
            if (st) {
                auto item = wire(list->structure(i), p);
                if (!item) return std::unexpected(item.error());
                result = record((*a)[i], *st, *item, p, depth + 1);
            } else if (e.is_pointer()) {
                auto item = wire(list->pointer(i), p);
                if (!item) return std::unexpected(item.error());
                result = pointer((*a)[i], e, *item, p, depth + 1);
            } else if (e.kind == W::void_) {
                if (!std::holds_alternative<std::nullptr_t>((*a)[i].data))
                    return fail(ErrorCode::type_mismatch, p, "Void requires null");
            } else result = list_scalar(*list, i, (*a)[i], e, p);
            if (!result) return result;
        }
        return {};
    }
    R pointer(const V& value, const schema::ResolvedType& t, impl::PointerBuilder target,
              const std::string& path, std::size_t depth) {
        if (std::holds_alternative<std::nullptr_t>(value.data)) return wire(target.clear(), path);
        switch (t.kind) {
        case W::text: {
            const auto* text = std::get_if<std::string>(&value.data);
            if (!text) return fail(ErrorCode::type_mismatch, path, "Expected Text string");
            return wire(target.set_text(*text), path);
        }
        case W::data: {
            const auto* a = std::get_if<V::Array>(&value.data);
            if (!a) return fail(ErrorCode::type_mismatch, path, "Data requires an array of bytes");
            if (a->size() > options.wire.max_list_elements || a->size() > options.wire.max_message_bytes)
                return fail(ErrorCode::limit, path, "Data size limit exceeded");
            std::vector<std::byte> bytes;
            bytes.reserve(a->size());
            schema::ResolvedType byte_type;
            byte_type.kind = W::uint8;
            for (std::size_t i = 0; i < a->size(); ++i) {
                auto p = detail::index_path(path, i);
                auto count = enter(p, depth + 1);
                if (!count) return count;
                auto b = scalar((*a)[i], byte_type, p);
                if (!b) return std::unexpected(b.error());
                bytes.push_back(std::byte(*b));
            }
            return wire(target.set_data(::cx::Bytes(bytes.data(), bytes.size())), path);
        }
        case W::structure: {
            const auto* st = structure(t.declaration);
            if (!st) return fail(ErrorCode::invalid_layout, path, "Structure declaration is missing or ambiguous");
            auto item = wire(target.init_struct(st->sections), path);
            if (!item) return std::unexpected(item.error());
            return record(value, *st, *item, path, depth);
        }
        case W::list: return list(value, t, target, path, depth);
        default: return fail(ErrorCode::invalid_layout, path, "Expected pointer type");
        }
    }
};
} // namespace

Result<::cx::Buffer> detail::encode_value(const Value& value, const schema::LayoutDocument& layout,
                                         std::string_view root_name, Options options) {
    Writer writer{layout, options};
    const auto* root = writer.structure(root_name);
    if (!root) return std::unexpected(Error{ErrorCode::unknown_root, "$", "Root structure is missing or ambiguous"});
    auto valid = writer.check_layout(*root, "$ ");
    if (!valid) return std::unexpected(valid.error());
    impl::Builder builder(options.wire, options.preferred_segment_words);
    auto target = Writer::wire(builder.root().init_struct(root->sections), "$ ");
    if (!target) return std::unexpected(target.error());
    auto result = writer.record(value, *root, *target, "$", 0);
    if (!result) return std::unexpected(result.error());
    return Writer::wire(builder.finish(), "$");
}

Result<::cx::Buffer> encode(const ::cx::json::value& object, const schema::LayoutDocument& layout,
                           std::string_view root_name, Options options) {
    detail::ImportState state{options};
    auto value = detail::import_value(object, state, 0);
    if (!value) return std::unexpected(value.error());
    return detail::encode_value(*value, layout, root_name, options);
}
} // namespace cx::model::capnp::dynamic
