// SPDX-License-Identifier: Apache-2.0
#include "capnp_model_input_errors.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <utility>
#include <variant>

namespace cx::model::capnp::schema {
namespace {
using Value = dynamic::detail::Value;
using Code = dynamic::ErrorCode;

const StructureLayout* structure(const LayoutDocument& layout, std::string_view name) {
    for (const auto& s : layout.structures) if (s.name == name) return &s;
    return nullptr;
}

const FieldLayout* field(const StructureLayout& s, std::string_view name) {
    for (const auto& f : s.fields) if (f.name == name) return &f;
    return nullptr;
}

bool signed_fits(const Value& v, unsigned bits) {
    const auto max = bits == 64 ? std::numeric_limits<std::int64_t>::max()
                                : (std::int64_t{1} << (bits - 1)) - 1;
    const auto min = -max - 1;
    if (auto p = std::get_if<std::int64_t>(&v.data)) return *p >= min && *p <= max;
    if (auto p = std::get_if<std::uint64_t>(&v.data)) return *p <= static_cast<std::uint64_t>(max);
    return false;
}

bool unsigned_fits(const Value& v, unsigned bits) {
    const auto max = bits == 64 ? std::numeric_limits<std::uint64_t>::max()
                                : (std::uint64_t{1} << bits) - 1;
    if (auto p = std::get_if<std::uint64_t>(&v.data)) return *p <= max;
    if (auto p = std::get_if<std::int64_t>(&v.data)) return *p >= 0 && static_cast<std::uint64_t>(*p) <= max;
    return false;
}

struct Normalizer {
    const LayoutDocument& layout;
    const ModelDescription& description;
    std::span<const std::string_view> required;
    dynamic::Options options;
    std::vector<dynamic::Error>& errors;

    void issue(Code code, std::string path, std::string message) {
        errors.push_back({code, std::move(path), std::move(message)});
    }

    void check(const Value& v, const ResolvedType& t, const std::string& path,
               std::size_t depth) {
        if (depth > std::min(options.max_depth, options.wire.max_depth)) {
            issue(Code::limit, path, "Maximum input depth exceeded");
            return;
        }
        if (std::holds_alternative<std::nullptr_t>(v.data) && t.is_pointer()) return;
        bool valid = false;
        bool numeric = false;
        switch (t.kind) {
        case WireType::void_: valid = std::holds_alternative<std::nullptr_t>(v.data); break;
        case WireType::boolean: valid = std::holds_alternative<bool>(v.data); break;
        case WireType::int8: valid = signed_fits(v, 8); numeric = true; break;
        case WireType::int16: valid = signed_fits(v, 16); numeric = true; break;
        case WireType::int32: valid = signed_fits(v, 32); numeric = true; break;
        case WireType::int64: valid = signed_fits(v, 64); numeric = true; break;
        case WireType::uint8: valid = unsigned_fits(v, 8); numeric = true; break;
        case WireType::uint16: valid = unsigned_fits(v, 16); numeric = true; break;
        case WireType::uint32: valid = unsigned_fits(v, 32); numeric = true; break;
        case WireType::uint64: valid = unsigned_fits(v, 64); numeric = true; break;
        case WireType::float32:
        case WireType::float64:
            numeric = true;
            if (auto p = std::get_if<double>(&v.data)) {
                valid = std::isfinite(*p) && (t.kind == WireType::float64 ||
                    std::abs(*p) <= std::numeric_limits<float>::max());
            } else valid = std::holds_alternative<std::int64_t>(v.data) ||
                           std::holds_alternative<std::uint64_t>(v.data);
            break;
        case WireType::text:
            if(auto text=std::get_if<std::string>(&v.data))valid=bool(::cx::TextView::check(*text));
            break;
        case WireType::data:
            if (std::holds_alternative<std::string>(v.data)) return;
            if (auto a = std::get_if<Value::Array>(&v.data)) {
                for (std::size_t i = 0; i < a->size(); ++i)
                    if (!unsigned_fits((*a)[i], 8))
                        issue(std::holds_alternative<std::int64_t>((*a)[i].data)||std::holds_alternative<std::uint64_t>((*a)[i].data)?
                            Code::out_of_range:Code::type_mismatch,dynamic::detail::index_path(path,i),"Expected a byte from 0 through 255");
                return;
            }
            break;
        case WireType::enumeration: {
            auto e = std::find_if(layout.enumerations.begin(), layout.enumerations.end(),
                [&](const auto& x) { return x.name == t.declaration; });
            if (e == layout.enumerations.end()) {
                issue(Code::invalid_layout, path, "Enumeration declaration not found");
                return;
            }
            if (auto p = std::get_if<std::string>(&v.data)) {
                for (const auto& item : e->enumerators) if (item.name == *p) return;
                issue(Code::unknown_enum, path, "Unknown enumeration name");
                return;
            }
            if(unsigned_fits(v,16)){
                const auto ordinal=std::holds_alternative<std::uint64_t>(v.data)?std::get<std::uint64_t>(v.data):
                    static_cast<std::uint64_t>(std::get<std::int64_t>(v.data));
                for(const auto& item:e->enumerators)if(item.ordinal==ordinal)return;
                issue(Code::unknown_enum,path,"Unknown enumeration ordinal");
            }else issue(std::holds_alternative<std::int64_t>(v.data)||std::holds_alternative<std::uint64_t>(v.data)?
                Code::out_of_range:Code::type_mismatch,path,"Expected an enumeration name or declared ordinal");
            return;
        }
        case WireType::list:
            if (t.arguments.size() != 1) {
                issue(Code::invalid_layout, path, "List requires one element type");
                return;
            }
            if (auto a = std::get_if<Value::Array>(&v.data)) {
                for (std::size_t i = 0; i < a->size(); ++i)
                    check((*a)[i], t.arguments.front(), dynamic::detail::index_path(path, i), depth + 1);
                return;
            }
            break;
        case WireType::structure:
            if (auto s = structure(layout, t.declaration)) {
                object(v, *s, path, depth, false);
            } else issue(Code::invalid_layout, path, "Structure declaration not found");
            return;
        }
        if (!valid) {
            const bool number = std::holds_alternative<std::int64_t>(v.data) ||
                std::holds_alternative<std::uint64_t>(v.data) || std::holds_alternative<double>(v.data);
            const bool integer = std::holds_alternative<std::int64_t>(v.data) ||
                std::holds_alternative<std::uint64_t>(v.data);
            const bool range = numeric && (t.kind == WireType::float32 || t.kind == WireType::float64 ? number : integer);
            issue(range ? Code::out_of_range : Code::type_mismatch, path,
                  range ? "Number outside supported range" : "Value does not match field type");
        }
    }

    void object(const Value& v, const StructureLayout& s, const std::string& path,
                std::size_t depth, bool root) {
        auto entries = std::get_if<Value::Object>(&v.data);
        if (!entries) {
            issue(Code::type_mismatch, path, "Expected an object");
            return;
        }
        std::set<std::string> seen;
        std::optional<std::uint16_t> union_member;
        for (const auto& [key, item] : *entries) {
            std::string canonical = key;
            if (root) {
                auto alias = description.alias_to_field.find(key);
                if (alias != description.alias_to_field.end()) canonical = alias->second;
            }
            const auto p = dynamic::detail::member_path(path, key);
            auto f = field(s, canonical);
            if (!f) {
                issue(Code::unknown_field, p, "Unknown field");
                continue;
            }
            if (!seen.insert(canonical).second) {
                issue(Code::duplicate_field, p, "Field supplied more than once: " + canonical);
            }
            if (f->discriminant) {
                if (union_member && *union_member != f->ordinal)
                    issue(Code::conflicting_union, p, "Multiple union members supplied");
                else union_member = f->ordinal;
            }
            check(item, f->type, p, depth + 1);
        }
        if (root) {
            for (auto name : required) {
                const auto p = dynamic::detail::member_path(path, name);
                if (!field(s, name)) issue(Code::invalid_layout, p, "Required name is not a canonical field");
                else if (!seen.contains(std::string(name))) issue(Code::missing_field, p, "Required field is absent");
            }
        }
    }

    Value canonicalize(Value v) const {
        if (auto entries = std::get_if<Value::Object>(&v.data)) {
            for (auto& [key, item] : *entries) {
                (void)item;
                auto alias = description.alias_to_field.find(key);
                if (alias != description.alias_to_field.end()) key = alias->second;
            }
        }
        return v;
    }
};

ModelInputReport normalize(const ::cx::json::value& input, const ModelDescription& description,
                           const LayoutDocument& layout, std::string_view root,
                           std::span<const std::string_view> required, dynamic::Options options) {
    ModelInputReport report;
    const auto* s = structure(layout, root);
    if (!s) {
        report.errors.push_back({Code::unknown_root, "$", "Root structure not found"});
        return report;
    }
    dynamic::detail::ImportState state{options};
    auto imported = dynamic::detail::import_value(input, state, 0);
    if (!imported) {
        report.errors.push_back(imported.error());
        return report;
    }
    Normalizer normalizer{layout, description, required, options, report.errors};
    normalizer.object(*imported, *s, "$", 0, true);
    if (report.errors.empty()) report.value = normalizer.canonicalize(std::move(*imported));
    return report;
}

std::optional<LayoutDocument> prepare_layout(const ModelDescription& description, ModelInputReport& report) {
    for(const auto& error:description.errors)
        report.errors.push_back({Code::invalid_layout,error.field.empty()?"$":dynamic::detail::member_path("$",error.field),error.error.message});
    if(!description.document)report.errors.push_back({Code::invalid_layout,"$","Model description has no document"});
    if(!report.errors.empty()){
        return {};
    }
    auto layout = layout_document(*description.document);
    if (!layout) {
        report.errors.push_back({Code::invalid_layout,"$",layout.error().message});
        return {};
    }
    return std::move(*layout);
}
} // namespace

ModelInputReport normalize_model_input(const ::cx::json::value& input,
    const ModelDescription& description, std::string_view root,
    std::span<const std::string_view> required, dynamic::Options options) {
    ModelInputReport report;
    auto layout = prepare_layout(description, report);
    if (!layout) return report;
    return normalize(input, description, *layout, root, required, options);
}

ModelInputEncoding encode_model_input(const ::cx::json::value& input,
    const ModelDescription& description, std::string_view root,
    std::span<const std::string_view> required, dynamic::Options options) {
    ModelInputEncoding result;
    auto layout = prepare_layout(description, result.input);
    if (!layout) return result;
    result.input = normalize(input, description, *layout, root, required, options);
    if (!result.input.accepted()) return result;
    auto encoded = dynamic::detail::encode_value(*result.input.value, *layout, root, options);
    if (!encoded) result.writer_error = encoded.error();
    else result.message = std::move(*encoded);
    return result;
}
} // namespace cx::model::capnp::schema
