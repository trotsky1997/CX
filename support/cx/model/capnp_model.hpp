// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/model.hpp>
#include "capnp.hpp"
#include <array>
#include <limits>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>

namespace cx::model::capnp::binding_impl {
namespace model = ::cx::model::impl;
namespace wire = ::cx::model::capnp::impl;
template<class> struct member_type;
template<class T, class C> struct member_type<T C::*> { using type = T; };
template<auto Member> using member_value = typename member_type<std::remove_cv_t<decltype(Member)>>::type;
template<auto Member, bool Pointer> struct WireField {
    static constexpr auto member = Member;
    static constexpr bool is_pointer = Pointer;
    static constexpr bool is_void = false;
    model::descriptor<Member> model;
    std::uint16_t ordinal;
    std::uint64_t slot;
    // The scalar default is XORed with encoded data. A pointer field
    // defaults to a null wire pointer. Its descriptor must not construct
    // the bound string, container or nested record just to describe it.
    std::conditional_t<Pointer,std::nullptr_t,member_value<Member>> default_value{};
};
template<auto Member>
constexpr auto scalar_field(std::uint16_t ordinal, std::uint64_t bit_offset,
                            model::descriptor<Member> descriptor,
                            member_value<Member> default_value = {}) {
    static_assert(wire::detail::Scalar<member_value<Member>>, "Scalar wire fields must be integer, float, bool, or enum");
    return WireField<Member, false>{descriptor, ordinal, bit_offset, default_value};
}
template<auto Member>
constexpr auto pointer_field(std::uint16_t ordinal, std::size_t pointer_index,
                             model::descriptor<Member> descriptor) {
    return WireField<Member, true>{descriptor, ordinal, pointer_index, {}};
}

template<auto Member> struct VoidField {
    static constexpr auto member=Member;
    static constexpr bool is_pointer=false;
    static constexpr bool is_void=true;
    model::descriptor<Member> model;
    std::uint16_t ordinal;
    std::uint64_t slot=0;
    std::monostate default_value{};
};
template<auto Member> constexpr auto void_field(std::uint16_t ordinal,model::descriptor<Member> descriptor) {
    static_assert(std::same_as<member_value<Member>,std::monostate>,"Void wire fields use std::monostate");
    return VoidField<Member>{descriptor,ordinal};
}
template<class T> struct selector_underlying { using type=T; };
template<class T> requires std::is_enum_v<T> struct selector_underlying<T> { using type=std::underlying_type_t<T>; };
template<auto Selector,class Field> struct UnionField : Field {
    static constexpr auto discriminant_member=Selector;
    std::uint64_t tag_bit_offset;
    std::uint16_t tag_value;
};
template<auto Selector,class Field> constexpr auto union_case(std::uint64_t tag_bit,std::uint16_t tag,Field field) {
    static_assert(std::same_as<typename selector_underlying<member_value<Selector>>::type,std::uint16_t>,
                  "A union selector must have unsigned 16-bit storage");
    return UnionField<Selector,Field>{std::move(field),tag_bit,tag};
}
template<class Field> inline constexpr bool union_field=requires{Field::discriminant_member;};
template<auto Member> inline constexpr char selector_identity=0;
template<class... F> struct WireSchema {
    wire::StructLayout layout;
    std::tuple<F...> fields;
    constexpr auto model_fields() const { return std::apply([](const auto&... field) { return model::fields(field.model...); }, fields); }
};
template<class... F> constexpr auto wire_schema(wire::StructLayout layout, F... fields) {
    return WireSchema<F...>{layout, std::tuple<F...>{std::move(fields)...}};
}
template<class T> concept BoundModel = requires { T::cx_capnp(); } || requires { cx_capnp_schema(std::type_identity<T>{}); };
template<BoundModel T> constexpr auto schema_for() {
    if constexpr (requires { T::cx_capnp(); }) return T::cx_capnp();
    else return cx_capnp_schema(std::type_identity<T>{});
}
inline void wire_error(model::state& state, const wire::Error& error) {
    state.error(error.code(), error.message, error.position.byte,
                model::wire_position{error.position.segment, error.position.word});
}
template<class T> constexpr unsigned scalar_width = std::is_enum_v<T> ? 16 : wire::detail::width<T>;
template<class T> constexpr wire::ElementSize scalar_element() {
    constexpr auto width = scalar_width<T>;
    if constexpr (width == 1) return wire::ElementSize::bit;
    else if constexpr (width == 8) return wire::ElementSize::byte;
    else if constexpr (width == 16) return wire::ElementSize::two_bytes;
    else if constexpr (width == 32) return wire::ElementSize::four_bytes;
    else return wire::ElementSize::eight_bytes;
}
template<class T> void check_rules(const T& value, model::state& state, const model::rules& rules) {
    if constexpr (model::nullable<T>::value) { if (value) check_rules(*value, state, rules); }
    else if constexpr (std::is_enum_v<T>) model::check_number(state, static_cast<std::underlying_type_t<T>>(value), rules);
    else if constexpr (std::integral<T> || std::floating_point<T>) model::check_number(state, value, rules);
    else if constexpr (std::same_as<T, std::string>) model::valid_text(state, value, rules);
    else if constexpr (model::sequence<T>::value) { state.items(value.size()); model::check_length(state, value.size(), rules, false); }
    else if constexpr (std::same_as<T, ::cx::Buffer>) model::check_length(state, value.size(), rules, false);
}
template<class Schema> bool check_schema(const Schema& schema, model::state& state) {
    struct Slot { std::uint16_t ordinal; bool pointer; std::uint64_t begin,end; bool arm; std::uint16_t tag; std::string_view name; };
    using Fields=decltype(std::declval<Schema>().fields);
    std::array<Slot,std::tuple_size_v<Fields>> slots{};std::size_t used=0;std::optional<std::uint64_t> discriminant;
    const void* selector=nullptr;const auto before=state.count;
    std::apply([&](const auto&... field){([&]{
        using F=std::remove_cvref_t<decltype(field)>;using T=member_value<F::member>;
        model::scope at(state,field.model.spec.key);
        std::uint64_t width=0;
        if constexpr(F::is_pointer)width=1;
        else if constexpr(!F::is_void)width=scalar_width<T>;
        const auto limit=F::is_pointer?schema.layout.pointer_count:static_cast<std::uint64_t>(schema.layout.data_words)*64;
        if(width&&(field.slot>limit||width>limit-field.slot||(!F::is_pointer&&field.slot%width!=0)))
            state.error("capnp_layout","Field slot exceeds or misaligns its explicit wire section");
        std::uint16_t tag=0;
        if constexpr(union_field<F>){
            tag=field.tag_value;
            const auto bits=static_cast<std::uint64_t>(schema.layout.data_words)*64;
            if(field.tag_bit_offset>bits||16>bits-field.tag_bit_offset||field.tag_bit_offset%16)
                state.error("capnp_layout","Union discriminant exceeds or misaligns the data section");
            const void* identity=&selector_identity<F::discriminant_member>;
            if(discriminant&&(*discriminant!=field.tag_bit_offset||selector!=identity))
                state.error("capnp_union","A bound record supports one explicit union selector");
            else{discriminant=field.tag_bit_offset;selector=identity;}
        }
        Slot slot{field.ordinal,F::is_pointer,field.slot,field.slot+width,union_field<F>,tag,field.model.spec.key};
        for(std::size_t i=0;i<used;++i){
            if(slots[i].ordinal==slot.ordinal)state.error("capnp_ordinal","Field ordinals must be unique");
            if(slots[i].arm&&slot.arm&&slots[i].tag==slot.tag)state.error("capnp_union","Union discriminant cases must be unique");
            const bool shared=slots[i].arm&&slot.arm&&slots[i].tag!=slot.tag;
            if(!shared&&slots[i].pointer==slot.pointer&&slots[i].begin<slots[i].end&&slot.begin<slot.end&&slots[i].begin<slot.end&&slot.begin<slots[i].end)
                state.error("capnp_layout","Wire field slots overlap outside distinct union arms");
        }
        slots[used++]=slot;
    }(),...);},schema.fields);
    if(discriminant)for(const auto& slot:slots)
        if(!slot.pointer&&slot.begin<slot.end&&slot.begin<*discriminant+16&&*discriminant<slot.end){
            model::scope at(state,slot.name);state.error("capnp_layout","A data field overlaps the union discriminant");
        }
    return state.count==before;
}
struct UnionState { bool present=false,matched=false,invalid=false;std::optional<wire::Position> position; };
template<class F,class T> bool active_field(const F& field,const T& value,model::state& state,UnionState& selected) {
    if constexpr(!union_field<F>)return true;
    else{
        selected.present=true;if(selected.invalid)return false;
        const auto tag=wire::detail::bits(value.*F::discriminant_member);
        if(tag>65535){state.error("capnp_discriminant","Union selector is outside its unsigned 16-bit range");selected.invalid=true;return false;}
        if(tag==field.tag_value){selected.matched=true;return true;}return false;
    }
}
inline void finish_union(model::state& state,const UnionState& selected) {
    if(!selected.present||selected.matched||selected.invalid)return;
    if(selected.position)state.error("capnp_discriminant","Union selector does not name a declared arm",selected.position->byte,
        model::wire_position{selected.position->segment,selected.position->word});
    else state.error("capnp_discriminant","Union selector does not name a declared arm");
}
template<class T> bool enum_value(T value, model::state& state) {
    static_assert(std::is_enum_v<T>);
    using U = std::underlying_type_t<T>;
    const auto n = static_cast<U>(value);
    if constexpr (std::signed_integral<U>) if (n < 0) { state.error("capnp_enum_range", "Enum value is outside the unsigned 16-bit wire range"); return false; }
    if (static_cast<std::uint64_t>(n) > 65535) { state.error("capnp_enum_range", "Enum value is outside the unsigned 16-bit wire range"); return false; }
    return true;
}
template<class T> void validate_existing(const T&, model::state&);
template<class T> void encode_record(const T&, wire::StructBuilder, model::state&);
template<class T> void decode_record(wire::StructReader, T&, model::state&);
template<class T> void encode_pointer(const T&, wire::PointerBuilder, model::state&);
template<class T> void decode_pointer(wire::PointerReader, T&, model::state&);
template<class T> void write_scalar(wire::StructBuilder target, std::uint64_t bit, T value, T default_value, model::state& state) {
    if constexpr (std::is_enum_v<T>) {
        if (!enum_value(value, state) || !enum_value(default_value, state)) return;
        auto result = target.set_scalar<std::uint16_t>(bit, static_cast<std::uint16_t>(value), static_cast<std::uint16_t>(default_value));
        if (!result) wire_error(state, result.error());
    } else {
        auto result = target.template set_scalar<T>(bit, value, default_value);
        if (!result) wire_error(state, result.error());
    }
}
template<class T> void read_scalar(wire::StructReader source, std::uint64_t bit, T& value, T default_value, model::state& state) {
    if constexpr (std::is_enum_v<T>) {
        if (!enum_value(default_value, state)) return;
        auto result = source.scalar<std::uint16_t>(bit, static_cast<std::uint16_t>(default_value));
        if (!result) wire_error(state, result.error());
        else {
            using U = std::underlying_type_t<T>;
            if (static_cast<std::uint64_t>(*result) > static_cast<std::uint64_t>(std::numeric_limits<U>::max()))
                state.error("capnp_enum_range", "Enum wire value is not representable by its C++ underlying type");
            else value = static_cast<T>(*result);
        }
    } else {
        auto result = source.template scalar<T>(bit, default_value);
        if (!result) wire_error(state, result.error());
        else value = *result;
    }
}
template<class T> void encode_sequence(const T& value, wire::PointerBuilder target, model::state& state) {
    using E = typename T::value_type;
    if (!state.items(value.size())) return;
    if constexpr (std::same_as<E,std::monostate>) {
        auto list=target.init_list(wire::ElementSize::empty,value.size());
        if(!list)wire_error(state,list.error());
    } else if constexpr (wire::detail::Scalar<E>) {
        auto list = target.init_list(scalar_element<E>(), value.size());
        if (!list) { wire_error(state, list.error()); return; }
        for (std::size_t i = 0; i < value.size() && !state.failure.truncated; ++i) {
            model::scope at(state, i);
            if constexpr (std::is_enum_v<E>) {
                if (!enum_value(value[i], state)) continue;
                auto result = list->template set_scalar<std::uint16_t>(i, static_cast<std::uint16_t>(value[i]));
                if (!result) wire_error(state, result.error());
            } else {
                E item = value[i]; // vector<bool> proxies are materialized.
                const auto before = state.count; check_rules(item, state, {});
                if (state.count != before) continue;
                auto result = list->template set_scalar<E>(i, item);
                if (!result) wire_error(state, result.error());
            }
        }
    } else if constexpr (BoundModel<E>) {
        auto schema = schema_for<E>();
        auto list = target.init_struct_list(schema.layout, value.size());
        if (!list) { wire_error(state, list.error()); return; }
        for (std::size_t i = 0; i < value.size() && !state.failure.truncated; ++i) {
            model::scope at(state, i); auto item = list->structure(i);
            if (!item) wire_error(state, item.error()); else encode_record(value[i], *item, state);
        }
    } else {
        auto list = target.init_list(wire::ElementSize::pointer, value.size());
        if (!list) { wire_error(state, list.error()); return; }
        for (std::size_t i = 0; i < value.size() && !state.failure.truncated; ++i) {
            model::scope at(state, i); auto item = list->pointer(i);
            if (!item) wire_error(state, item.error()); else encode_pointer(value[i], *item, state);
        }
    }
}
template<class T> void decode_sequence(wire::PointerReader source, T& value, model::state& state) {
    using E = typename T::value_type;
    auto list = source.as_list();
    if (!list) { wire_error(state, list.error()); return; }
    if (!state.items(list->size())) return;
    if constexpr (model::sequence<T>::fixed) {
        if (list->size() != model::sequence<T>::size) { state.error("tuple_length", "List length differs from the fixed array extent"); return; }
    } else value.resize(static_cast<std::size_t>(list->size()));
    for (std::size_t i = 0; i < list->size() && !state.failure.truncated; ++i) {
        model::scope at(state, i);
        if constexpr (std::same_as<E,std::monostate>) { value[i]=std::monostate{}; }
        else if constexpr (wire::detail::Scalar<E>) {
            if constexpr (std::is_enum_v<E>) {
                auto item = list->scalar<std::uint16_t>(i);
                if (!item) wire_error(state, item.error());
                else {
                    using U = std::underlying_type_t<E>;
                    if (static_cast<std::uint64_t>(*item) > static_cast<std::uint64_t>(std::numeric_limits<U>::max()))
                        state.error("capnp_enum_range", "Enum wire value is not representable by its C++ underlying type");
                    else value[i] = static_cast<E>(*item);
                }
            } else {
                auto item = list->template scalar<E>(i);
                if (!item) wire_error(state, item.error());
                else { value[i] = *item; check_rules(*item, state, {}); }
            }
        } else if constexpr (BoundModel<E>) {
            auto item = list->structure(i);
            if (!item) wire_error(state, item.error()); else decode_record(*item, value[i], state);
        } else {
            auto item = list->pointer(i);
            if (!item) wire_error(state, item.error()); else decode_pointer(*item, value[i], state);
        }
    }
}
template<class T> void encode_pointer(const T& value, wire::PointerBuilder target, model::state& state) {
    if (state.failure.truncated || !state.depth()) return;
    if constexpr (model::nullable<T>::value) {
        static_assert(!wire::detail::Scalar<typename model::nullable<T>::type>, "Nullable scalar fields need an explicit presence field or union schema");
        if (!value) { auto cleared = target.clear(); if (!cleared) wire_error(state, cleared.error()); }
        else encode_pointer(*value, target, state);
    } else if constexpr (std::same_as<T, std::string>) {
        auto result = target.set_text(value); if (!result) wire_error(state, result.error());
    } else if constexpr (std::same_as<T, ::cx::Buffer>) {
        auto result = target.set_data(value.bytes()); if (!result) wire_error(state, result.error());
    } else if constexpr (model::sequence<T>::value) encode_sequence(value, target, state);
    else if constexpr (BoundModel<T>) {
        auto schema = schema_for<T>(); auto record = target.init_struct(schema.layout);
        if (!record) wire_error(state, record.error()); else encode_record(value, *record, state);
    } else state.error("capnp_binding_type", "Pointer member requires Text, Data, a sequence, or an explicitly bound model");
}
template<class T> void decode_pointer(wire::PointerReader source, T& value, model::state& state) {
    if (state.failure.truncated || !state.depth()) return;
    if constexpr (model::nullable<T>::value) {
        static_assert(!wire::detail::Scalar<typename model::nullable<T>::type>, "Nullable scalar fields need an explicit presence field or union schema");
        if (source.is_null()) value.reset();
        else { typename model::nullable<T>::type item{}; decode_pointer(source, item, state); value = std::move(item); }
    } else {
        // A missing pointer preserves the owning model's constructor default.
        if (source.is_null()) { validate_existing(value, state); return; }
        if constexpr (std::same_as<T, std::string>) {
            auto result = source.text(); if (!result) wire_error(state, result.error()); else value.assign(*result);
        } else if constexpr (std::same_as<T, ::cx::Buffer>) {
            auto result = source.data(); if (!result) wire_error(state, result.error()); else value = ::cx::Buffer::copy(*result);
        } else if constexpr (model::sequence<T>::value) decode_sequence(source, value, state);
        else if constexpr (BoundModel<T>) {
            auto record = source.as_struct(); if (!record) wire_error(state, record.error()); else decode_record(*record, value, state);
        } else state.error("capnp_binding_type", "Pointer member requires Text, Data, a sequence, or an explicitly bound model");
    }
}
template<class T> void validate_existing(const T& value, model::state& state) {
    if(state.failure.truncated||!state.depth())return;
    if constexpr(model::nullable<T>::value){if(value)validate_existing(*value,state);}
    else if constexpr(std::same_as<T,std::monostate>){ }
    else if constexpr(wire::detail::Scalar<T>){check_rules(value,state,{});if constexpr(std::is_enum_v<T>)enum_value(value,state);}
    else if constexpr(std::same_as<T,std::string>)model::valid_text(state,value);
    else if constexpr(std::same_as<T,::cx::Buffer>){ }
    else if constexpr(model::sequence<T>::value){
        if(!state.items(value.size()))return;using E=typename T::value_type;
        for(std::size_t i=0;i<value.size()&&!state.failure.truncated;++i){model::scope at(state,i);
            if constexpr(std::same_as<E,bool>){bool item=value[i];validate_existing(item,state);}else validate_existing(value[i],state);}
    } else if constexpr(BoundModel<T>){
        auto schema=schema_for<T>();if(!check_schema(schema,state))return;
        const auto before=state.count;UnionState selected;
        std::apply([&](const auto&... field){([&]{
            if(state.failure.truncated)return;using F=std::remove_cvref_t<decltype(field)>;
            if(!active_field(field,value,state,selected))return;
            model::scope at(state,field.model.spec.key);const auto& member=value.*F::member;
            check_rules(member,state,field.model.spec);
            if constexpr(F::is_pointer)validate_existing(member,state);
            else if constexpr(!F::is_void&&std::is_enum_v<member_value<F::member>>)enum_value(member,state);
        }(),...);},schema.fields);
        finish_union(state,selected);model::validate_record(value,state,before);
    } else state.error("capnp_binding_type","Pointer member requires Text, Data, a sequence, or an explicitly bound model");
}
template<class T> void encode_record(const T& value, wire::StructBuilder target, model::state& state) {
    if(state.failure.truncated||!state.depth())return;
    auto schema=schema_for<T>();if(!check_schema(schema,state))return;
    const auto before=state.count;UnionState selected;
    std::apply([&](const auto&... field){([&]{
        if(state.failure.truncated)return;using F=std::remove_cvref_t<decltype(field)>;
        if constexpr(union_field<F>)if(!selected.present){
            const auto tag=wire::detail::bits(value.*F::discriminant_member);
            if(tag<=65535){auto result=target.set_scalar<std::uint16_t>(field.tag_bit_offset,static_cast<std::uint16_t>(tag));
                if(!result){wire_error(state,result.error());selected.invalid=true;}}
        }
        if(!active_field(field,value,state,selected))return;
        model::scope at(state,field.model.spec.key);const auto& member=value.*F::member;
        const auto field_before=state.count;check_rules(member,state,field.model.spec);if(state.count!=field_before)return;
        if constexpr(F::is_pointer){auto slot=target.pointer(static_cast<std::size_t>(field.slot));
            if(!slot)wire_error(state,slot.error());else encode_pointer(member,*slot,state);}
        else if constexpr(!F::is_void)write_scalar(target,field.slot,member,field.default_value,state);
    }(),...);},schema.fields);
    finish_union(state,selected);model::validate_record(value,state,before);
}
template<class T> void decode_record(wire::StructReader source, T& value, model::state& state) {
    if(state.failure.truncated||!state.depth())return;
    auto schema=schema_for<T>();if(!check_schema(schema,state))return;
    const auto before=state.count;UnionState selected;
    std::apply([&](const auto&... field){([&]{
        if(state.failure.truncated)return;using F=std::remove_cvref_t<decltype(field)>;
        if constexpr(union_field<F>)if(!selected.present){
            auto tag=source.scalar<std::uint16_t>(field.tag_bit_offset);
            if(!tag){wire_error(state,tag.error());selected.invalid=true;selected.present=true;}
            else{using S=member_value<F::discriminant_member>;value.*F::discriminant_member=static_cast<S>(*tag);
                selected.position=source.position();selected.position->word+=field.tag_bit_offset/64;selected.position->byte+=field.tag_bit_offset/8;}
        }
        if(!active_field(field,value,state,selected))return;
        model::scope at(state,field.model.spec.key);auto& member=value.*F::member;
        if constexpr(F::is_pointer)decode_pointer(source.pointer(static_cast<std::size_t>(field.slot)),member,state);
        else if constexpr(F::is_void)member=std::monostate{};
        else read_scalar(source,field.slot,member,field.default_value,state);
        check_rules(member,state,field.model.spec);
    }(),...);},schema.fields);
    finish_union(state,selected);model::validate_record(value,state,before);
}
struct CodecOptions {
    model::options model{};
    wire::Limits wire{};
    std::size_t preferred_segment_words = 1024;
    bool packed = false;
};
template<BoundModel T> model::result<::cx::Buffer> encode_model(const T& value, CodecOptions options = {}) {
    options.wire.max_message_bytes = std::min(options.wire.max_message_bytes, options.model.max_bytes);
    options.wire.max_depth = std::min(options.wire.max_depth, options.model.max_depth);
    wire::Builder builder(options.wire, options.preferred_segment_words);
    model::state state{options.model}; auto schema = schema_for<T>();
    auto root = builder.root().init_struct(schema.layout);
    if (!root) wire_error(state, root.error()); else encode_record(value, *root, state);
    if (state.count) return std::unexpected(std::move(state.failure));
    auto output = options.packed ? builder.finish_packed() : builder.finish();
    if (!output) { wire_error(state, output.error()); return std::unexpected(std::move(state.failure)); }
    return std::move(*output);
}
template<BoundModel T> model::result<T> decode_model(::cx::Bytes input, CodecOptions options = {}) {
    options.wire.max_message_bytes = std::min(options.wire.max_message_bytes, options.model.max_bytes);
    options.wire.max_depth = std::min(options.wire.max_depth, options.model.max_depth);
    model::state state{options.model}; ::cx::Buffer unpacked;
    if (options.packed) {
        auto bytes = wire::unpack(input, options.wire);
        if (!bytes) { wire_error(state, bytes.error()); return std::unexpected(std::move(state.failure)); }
        unpacked = std::move(*bytes); input = unpacked.bytes();
    }
    auto reader = wire::Reader::parse(input, options.wire);
    if (!reader) { wire_error(state, reader.error()); return std::unexpected(std::move(state.failure)); }
    auto root = reader->root().as_struct();
    if (!root) { wire_error(state, root.error()); return std::unexpected(std::move(state.failure)); }
    T value{}; decode_record(*root, value, state);
    if (state.count) return std::unexpected(std::move(state.failure));
    return value;
}
} // namespace cx::model::capnp::binding_impl
#ifndef CX_MODEL_CAPNP_BINDING_BUILDING_MODULE
namespace cx::model::capnp {
#include "capnp/binding_names.inc"
}
#endif
