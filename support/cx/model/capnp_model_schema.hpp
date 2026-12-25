// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/model/codec.hpp>
#include <cx/core/buffer.hpp>
#include "capnp_schema_emit.hpp"

#include <array>
#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <tuple>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace cx::model::capnp::schema {

// Cap'n Proto pointer fields are naturally nullable. Scalar optional values
// need an explicit presence field or union and are rejected here.
enum class OptionalPolicy { reject, pointer_is_nullable };

struct ModelOptions {
    std::string_view name;
    std::uint64_t file_id;
    OptionalPolicy optional_policy = OptionalPolicy::pointer_is_nullable;
};

template<auto Member>
struct FieldOptions {
    static constexpr auto member = Member;
    std::uint16_t ordinal;
    std::optional<std::string> scalar_default;
    std::optional<Type> wire_type;
    std::vector<std::string> aliases;
};

template<auto Member>
constexpr auto field_options(std::uint16_t ordinal,
                             std::optional<std::string> scalar_default = {}) {
    return FieldOptions<Member>{ordinal, std::move(scalar_default)};
}

namespace detail {
template<class T> struct member_type;
template<class T, class C> struct member_type<T C::*> { using type = T; };
template<auto M> using member_value = typename member_type<std::remove_cv_t<decltype(M)>>::type;

template<class T> struct optional_type : std::false_type { using type = T; };
template<class T> struct optional_type<std::optional<T>> : std::true_type { using type = T; };

template<class T> std::expected<Type, Error> type_of(OptionalPolicy policy) {
    using V = std::remove_cv_t<T>;
    if constexpr (optional_type<V>::value) {
        using U = typename optional_type<V>::type;
        if constexpr ((std::is_arithmetic_v<U> || cx::model::impl::duration_type<U>::value)) {
            return std::unexpected(Error{{}, "optional scalar fields require an explicit presence field or union"});
        } else {
            if (policy == OptionalPolicy::reject)
                return std::unexpected(Error{{}, "optional fields are disabled by the selected policy"});
            return type_of<U>(policy);
        }
    } else if constexpr (std::same_as<V, bool>) return Type{"Bool", {}};
    else if constexpr (std::same_as<V, std::byte>) return Type{"UInt8", {}};
    else if constexpr (std::same_as<V, std::int8_t>) return Type{"Int8", {}};
    else if constexpr (std::same_as<V, std::int16_t>) return Type{"Int16", {}};
    else if constexpr (std::same_as<V, std::int32_t>) return Type{"Int32", {}};
    else if constexpr (std::same_as<V, std::int64_t>) return Type{"Int64", {}};
    else if constexpr (std::same_as<V, std::uint8_t>) return Type{"UInt8", {}};
    else if constexpr (std::same_as<V, std::uint16_t>) return Type{"UInt16", {}};
    else if constexpr (std::same_as<V, std::uint32_t>) return Type{"UInt32", {}};
    else if constexpr (std::same_as<V, std::uint64_t>) return Type{"UInt64", {}};
    else if constexpr (std::same_as<V, float>) return Type{"Float32", {}};
    else if constexpr (std::same_as<V, double>) return Type{"Float64", {}};
    else if constexpr (cx::model::impl::duration_type<V>::value) {
        using R=typename V::rep;
        if constexpr (std::integral<R> && (sizeof(R)==1 || sizeof(R)==2 || sizeof(R)==4 || sizeof(R)==8)) {
            return Type{std::string(std::is_signed_v<R>?"Int":"UInt")+std::to_string(sizeof(R)*8),{}};
        } else return type_of<R>(policy);
    }
    else if constexpr (std::same_as<V, std::string> || std::same_as<V, std::u8string> ||
                       std::same_as<V, std::u16string> || std::same_as<V, std::u32string> ||
                       std::same_as<V, std::wstring>) return Type{"Text", {}};
    else if constexpr (std::same_as<V, std::chrono::year_month_day> ||
                       std::same_as<V, std::chrono::sys_days>) return Type{"Text", {}};
    else if constexpr (std::same_as<V, ::cx::Buffer>) return Type{"Data", {}};
    else if constexpr (cx::model::impl::complex_type<V>::value) {
        auto component=type_of<typename V::value_type>(policy);
        if(!component)return std::unexpected(component.error());
        return Type{"List",{std::move(*component)}};
    }
    else if constexpr (cx::model::impl::sequence<V>::value) {
        using E = typename V::value_type;
        auto element = type_of<E>(policy);
        if (!element) return std::unexpected(element.error());
        return Type{"List", {std::move(*element)}};
    } else {
        return std::unexpected(Error{{}, "unsupported model field type; supported leaves are fixed-width scalars, Text, Data, and lists of those types"});
    }
}

template<auto M,class... O>
const FieldOptions<M>* find_options(const std::tuple<O...>& options,std::size_t& matches) {
    const FieldOptions<M>* found=nullptr;
    auto consider=[&](const auto& option) {
        using Option=std::remove_cvref_t<decltype(option)>;
        if constexpr (std::same_as<Option,FieldOptions<M>>) {
            ++matches;found=&option;
        }
    };
    std::apply([&](const auto&... option){(consider(option),...);},options);
    return found;
}

inline bool valid_name(std::string_view name) {
    if (name.empty() || !(std::isalpha(static_cast<unsigned char>(name.front())) || name.front() == '_')) return false;
    for (unsigned char c : name)
        if (!(std::isalnum(c) || c == '_')) return false;
    return true;
}
} // namespace detail

template<auto Member>
FieldOptions<Member> field_model(std::uint16_t ordinal, Type type,
    std::vector<std::string> aliases={},std::optional<std::string> default_expression={}){
    return {ordinal,std::move(default_expression),std::move(type),std::move(aliases)};
}

struct ModelFieldError {
    std::string field;
    Error error;
};
struct ModelDescription {
    std::optional<Document> document;
    std::vector<ModelFieldError> errors;
    std::map<std::string,std::string> alias_to_field;
    std::set<std::string> nullable_fields;
};

// Every descriptor has a stable, explicitly supplied ordinal. Named nested
// fields and list schemas may supply a wire Type; no C++ pointer or ABI layout
// is inferred. Alias names are metadata for dynamic/model input mapping.
template<class T,class... O>
ModelDescription describe_model_fields(ModelOptions model,O... supplied){
    ModelDescription report;
    auto issue=[&](std::string field,std::string message){
        report.errors.push_back({std::move(field),Error{{},std::move(message)}});
    };
    if(!detail::valid_name(model.name))issue("","invalid Cap'n Proto structure name");
    if(!model.file_id)issue("","file ID must be nonzero");
    const auto options=std::tuple<O...>{std::move(supplied)...};
    Declaration structure;structure.kind=Kind::structure;structure.name=std::string(model.name);
    const auto descriptors=cx::model::impl::layout<T>;
    std::set<std::uint16_t> ordinals;
    std::set<std::string> names;
    std::size_t matched_options=0;
    std::apply([&](const auto&... descriptor){
        ([&]{
            using D=std::remove_cvref_t<decltype(descriptor)>;
            using M=detail::member_value<D::member>;
            const std::string name(descriptor.spec.key);
            std::size_t matches=0;
            const auto* setting=detail::find_options<D::member>(options,matches);
            matched_options+=matches;
            if(!detail::valid_name(name)||!names.insert(name).second){issue(name,"invalid or duplicate field name");return;}
            if(matches!=1){issue(name,"field requires exactly one explicit ordinal");return;}
            if(!ordinals.insert(setting->ordinal).second){issue(name,"duplicate Cap'n Proto field ordinal");return;}
            if constexpr (detail::optional_type<std::remove_cv_t<M>>::value) {
                using U=typename detail::optional_type<std::remove_cv_t<M>>::type;
                report.nullable_fields.insert(name);
                if(setting->scalar_default) {
                    issue(name,"optional pointer fields cannot specify an explicit wire default; null represents absence");return;
                }
                if(model.optional_policy==OptionalPolicy::reject) {
                    issue(name,"optional fields are disabled by the selected policy");return;
                }
                if constexpr ((std::is_arithmetic_v<U> || cx::model::impl::duration_type<U>::value)) {
                    issue(name,"optional scalar fields require an explicit presence field or union");return;
                }
                if(setting->wire_type) {
                    const auto& wire_name=setting->wire_type->name;
                    constexpr std::string_view scalar_names[]={
                        "Void","Bool","Int8","Int16","Int32","Int64","UInt8","UInt16",
                        "UInt32","UInt64","Float32","Float64"
                    };
                    if(std::find(std::begin(scalar_names),std::end(scalar_names),wire_name)!=std::end(scalar_names)) {
                        issue(name,"optional fields cannot override to a scalar wire type without explicit presence");return;
                    }
                }
            }
            auto type=setting->wire_type?std::expected<Type,Error>(*setting->wire_type):detail::type_of<M>(model.optional_policy);
            if(!type){report.errors.push_back({name,type.error()});return;}
            if(type->name.empty()){issue(name,"empty declared wire type");return;}
            Field field;field.name=name;field.ordinal=setting->ordinal;field.type=std::move(*type);
            field.default_expression=setting->scalar_default;
            structure.fields.push_back(std::move(field));
            for(const auto& alias:setting->aliases){
                if(alias.empty()||!report.alias_to_field.emplace(alias,name).second)issue(name,"empty or duplicate field alias");
            }
        }(),...);
    },descriptors);
    if(matched_options!=sizeof...(O))issue("","field option refers to an unknown descriptor");
    for(const auto& [alias,name]:report.alias_to_field)if(names.contains(alias))issue(name,"alias conflicts with a canonical field");
    for(std::size_t i=0;i<ordinals.size();++i)if(!ordinals.contains(static_cast<std::uint16_t>(i))){
        issue("","field ordinals must form a contiguous Cap'n Proto sequence");break;
    }
    if(report.errors.empty()){
        std::sort(structure.fields.begin(),structure.fields.end(),[](const Field& a,const Field& b){return a.ordinal<b.ordinal;});
        Document document;document.file_id=model.file_id;document.declarations.push_back(std::move(structure));
        report.document=std::move(document);
    }
    return report;
}

template<class T,class... O>
std::expected<Document,Error> describe_model(ModelOptions model,O... supplied){
    auto result=describe_model_fields<T>(model,std::move(supplied)...);
    if(!result.document)return std::unexpected(std::move(result.errors.front().error));
    return std::move(*result.document);
}

template<class T, class... O>
std::expected<std::string, Error> emit_model(ModelOptions model, O... fields) {
    auto document = describe_model<T>(model, std::move(fields)...);
    if (!document) return std::unexpected(document.error());
    return emit(*document);
}

} // namespace cx::model::capnp::schema
