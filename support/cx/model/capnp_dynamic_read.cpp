// SPDX-License-Identifier: Apache-2.0
#include "capnp_dynamic_path.hpp"
#include <bit>
#include <cmath>
#include <limits>

namespace cx::model::capnp::dynamic {
namespace {
using Value = ::cx::json::value;
using Array = ::cx::json::array;
using Object = ::cx::json::object;
using W = schema::WireType;
using Storage = schema::FieldStorage;

struct Decoder {
    const schema::LayoutDocument& layout;
    Options options;
    std::size_t count = 0;
    std::size_t* observed_count=nullptr;

    static std::unexpected<Error> fail(ErrorCode code, const std::string& path, std::string message) {
        return std::unexpected(Error{code, path, std::move(message)});
    }
    template<class T> static Result<T> wire(impl::Result<T> result, const std::string& path) {
        if (!result) return std::unexpected(Error{ErrorCode::wire_error, path,
            std::string(result.error().message), result.error().kind});
        return std::move(*result);
    }
    Result<void> enter(const std::string& path, std::size_t depth) {
        if (count >= options.max_values || depth > std::min(options.max_depth, options.wire.max_depth))
            return fail(ErrorCode::limit, path, "Dynamic decoding value or depth limit exceeded");
        ++count;
        if(observed_count)*observed_count=count;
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

    template<class T> static Result<Value> floating(T n, const std::string& path) {
        if (!std::isfinite(n)) return fail(ErrorCode::out_of_range, path, "JSON only supports finite numbers");
        return Value(static_cast<double>(n));
    }
    Result<Value> scalar(const schema::ResolvedType& t, std::uint64_t bits, const std::string& path) {
        switch (t.kind) {
        case W::void_: return Value(nullptr);
        case W::boolean: return Value(bool(bits & 1));
        case W::int8: return Value(std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(bits)));
        case W::int16: return Value(std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(bits)));
        case W::int32: return Value(std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(bits)));
        case W::int64: return Value(std::bit_cast<std::int64_t>(bits));
        case W::uint8: return Value(static_cast<std::uint8_t>(bits));
        case W::uint16: return Value(static_cast<std::uint16_t>(bits));
        case W::uint32: return Value(static_cast<std::uint32_t>(bits));
        case W::uint64: return Value(bits);
        case W::float32: return floating(std::bit_cast<float>(static_cast<std::uint32_t>(bits)), path);
        case W::float64: return floating(std::bit_cast<double>(bits), path);
        case W::enumeration:
            for (const auto& e : layout.enumerations) if (e.name == t.declaration) {
                for (const auto& item : e.enumerators)
                    if (item.ordinal == bits) return Value(item.name);
                return fail(ErrorCode::unknown_enum, path, "Unknown enum ordinal");
            }
            return fail(ErrorCode::invalid_layout, path, "Unknown enum declaration");
        default: return fail(ErrorCode::invalid_layout, path, "Expected scalar type");
        }
    }

    template<class Read> Result<Value> read_scalar(const schema::ResolvedType& t, Read read,
                                                   const std::string& path) {
        auto sized = [&]<class U>() -> Result<Value> {
            auto bits = wire(read.template operator()<U>(), path);
            if (!bits) return std::unexpected(bits.error());
            return scalar(t, static_cast<std::uint64_t>(*bits), path);
        };
        switch (t.data_bits()) {
        case 0: return scalar(t, 0, path);
        case 1: return sized.template operator()<bool>();
        case 8: return sized.template operator()<std::uint8_t>();
        case 16: return sized.template operator()<std::uint16_t>();
        case 32: return sized.template operator()<std::uint32_t>();
        case 64: return sized.template operator()<std::uint64_t>();
        default: return fail(ErrorCode::invalid_layout, path, "Unsupported scalar width");
        }
    }

    Result<Value> data(::cx::Bytes bytes, const std::string& path, std::size_t depth) {
        Array result;
        if (bytes.size() > options.max_values - count ||
            bytes.size() > options.wire.max_list_elements)
            return fail(ErrorCode::limit, path, "Data value exceeds the decoding limit");
        result.reserve(bytes.size());
        for (std::size_t i = 0; i < bytes.size(); ++i) {
            auto entered = enter(detail::index_path(path, i), depth + 1);
            if (!entered) return std::unexpected(entered.error());
            result.emplace_back(std::to_integer<unsigned>(bytes[i]));
        }
        return Value(std::move(result));
    }

    Result<Value> defaults(const schema::ResolvedType& t, const schema::DefaultValue& v,
                           const std::string& path, std::size_t depth) {
        if (!t.is_pointer()) return scalar(t, v.bits, path);
        if (!v.explicit_value) return Value(nullptr);
        switch (t.kind) {
        case W::text: return Value(v.text);
        case W::data: return data(std::as_bytes(std::span(v.text.data(), v.text.size())), path, depth);
        case W::list: {
            if (t.arguments.size() != 1) return fail(ErrorCode::invalid_layout, path, "Missing default list element type");
            if (v.elements.size() > options.max_values - count)
                return fail(ErrorCode::limit, path, "Default list exceeds the decoding limit");
            Array values;
            values.reserve(v.elements.size());
            for (std::size_t i = 0; i < v.elements.size(); ++i) {
                auto key = detail::index_path(path, i);
                auto entered = enter(key, depth + 1);
                if (!entered) return std::unexpected(entered.error());
                auto item = defaults(t.arguments.front(), v.elements[i], key, depth + 1);
                if (!item) return std::unexpected(item.error());
                values.push_back(std::move(*item));
            }
            return Value(std::move(values));
        }
        case W::structure: {
            auto* s = structure(t.declaration);
            if (!s || v.names.size() != v.elements.size())
                return fail(ErrorCode::invalid_layout, path, "Invalid default structure");
            Object values;
            for (std::size_t i = 0; i < v.names.size(); ++i) {
                auto key = detail::member_path(path, v.names[i]);
                auto field = std::find_if(s->fields.begin(), s->fields.end(), [&](const auto& f) { return f.name == v.names[i]; });
                if (field == s->fields.end()) return fail(ErrorCode::invalid_layout, key, "Unknown default structure field");
                auto entered = enter(key, depth + 1);
                if (!entered) return std::unexpected(entered.error());
                auto item = defaults(field->type, v.elements[i], key, depth + 1);
                if (!item) return std::unexpected(item.error());
                values.emplace(v.names[i], std::move(*item));
            }
            return Value(std::move(values));
        }
        default: return fail(ErrorCode::unsupported_default, path, "Unsupported pointer default");
        }
    }

    Result<Value> record(const schema::StructureLayout& s, impl::StructReader reader,
                         const std::string& path, std::size_t depth) {
        Object values;
        std::uint16_t tag = 0;
        bool selected = false;
        if (s.discriminant_bit_offset) {
            auto discriminator = wire(reader.scalar<std::uint16_t>(*s.discriminant_bit_offset), path);
            if (!discriminator) return std::unexpected(discriminator.error());
            tag = *discriminator;
        }
        for (const auto& field : s.fields) {
            if (field.discriminant) {
                if (!s.discriminant_bit_offset) return fail(ErrorCode::invalid_layout, path, "Missing union discriminator");
                if (*field.discriminant != tag) continue;
                selected = true;
            }
            auto key = detail::member_path(path, field.name);
            auto entered = enter(key, depth + 1);
            if (!entered) return std::unexpected(entered.error());
            Result<Value> item = Value(nullptr);
            if (field.type.kind == W::void_) {
                item = Value(nullptr);
            } else if (field.storage == Storage::data && !field.type.is_pointer()) {
                item = read_scalar(field.type, [&]<class U>() {
                    return reader.scalar<U>(field.bit_offset, static_cast<U>(field.default_value.bits));
                }, key);
            } else if (field.storage == Storage::pointer && field.type.is_pointer()) {
                auto pointer = reader.pointer(field.pointer_index);
                item = pointer.is_null() ? defaults(field.type, field.default_value, key, depth + 1)
                                         : pointer_value(field.type, pointer, key, depth + 1);
            } else {
                return fail(ErrorCode::invalid_layout, key, "Field storage differs from declared type");
            }
            if (!item) return std::unexpected(item.error());
            values.emplace(field.name, std::move(*item));
        }
        if (s.discriminant_bit_offset && !selected)
            return fail(ErrorCode::out_of_range, path, "Unknown union discriminator");
        return Value(std::move(values));
    }

    Result<Value> list(const schema::ResolvedType& t, impl::ListReader reader,
                       const std::string& path, std::size_t depth) {
        if (t.arguments.size() != 1)
            return fail(ErrorCode::invalid_layout, path, "List requires one element type");
        if (reader.size() > options.max_values - count)
            return fail(ErrorCode::limit, path, "List exceeds the decoding limit");
        const auto& element = t.arguments.front();
        const auto* s = element.kind == W::structure ? structure(element.declaration) : nullptr;
        if (element.kind == W::structure && !s)
            return fail(ErrorCode::invalid_layout, path, "Unknown list structure");
        Array result;
        result.reserve(static_cast<std::size_t>(reader.size()));
        for (std::size_t i = 0; i < reader.size(); ++i) {
            auto key = detail::index_path(path, i);
            auto entered = enter(key, depth + 1);
            if (!entered) return std::unexpected(entered.error());
            Result<Value> item = Value(nullptr);
            if (s) {
                auto entry = wire(reader.structure(i), key);
                if (!entry) return std::unexpected(entry.error());
                item = record(*s, *entry, key, depth + 1);
            } else if (element.is_pointer()) {
                auto entry = wire(reader.pointer(i), key);
                if (!entry) return std::unexpected(entry.error());
                item = pointer_value(element, *entry, key, depth + 1);
            } else {
                item = read_scalar(element, [&]<class U>() { return reader.scalar<U>(i); }, key);
            }
            if (!item) return std::unexpected(item.error());
            result.push_back(std::move(*item));
        }
        return Value(std::move(result));
    }

    Result<Value> pointer_value(const schema::ResolvedType& t, impl::PointerReader pointer,
                                const std::string& path, std::size_t depth) {
        if (pointer.is_null()) return Value(nullptr);
        switch (t.kind) {
        case W::text: {
            auto text = wire(pointer.text(), path);
            if (!text) return std::unexpected(text.error());
            return Value(*text);
        }
        case W::data: {
            auto bytes = wire(pointer.data(), path);
            if (!bytes) return std::unexpected(bytes.error());
            return data(*bytes, path, depth);
        }
        case W::structure: {
            auto* s = structure(t.declaration);
            if (!s) return fail(ErrorCode::invalid_layout, path, "Unknown structure declaration");
            auto reader = wire(pointer.as_struct(), path);
            if (!reader) return std::unexpected(reader.error());
            return record(*s, *reader, path, depth);
        }
        case W::list: {
            auto reader = wire(pointer.as_list(), path);
            if (!reader) return std::unexpected(reader.error());
            return list(t, *reader, path, depth);
        }
        default: return fail(ErrorCode::invalid_layout, path, "Expected pointer type");
        }
    }
};
}

Result<::cx::json::value> decode(::cx::Bytes message, const schema::LayoutDocument& layout,
                                std::string_view root_name, Options options) {
    Decoder decoder{layout, options};
    auto root = decoder.structure(root_name);
    if (!root) return Decoder::fail(ErrorCode::unknown_root, "$", "Root structure is missing or ambiguous");
    auto entered = decoder.enter("$", 0);
    if (!entered) return std::unexpected(entered.error());
    auto reader = Decoder::wire(impl::Reader::parse(message, options.wire), "$");
    if (!reader) return std::unexpected(reader.error());
    auto structure = Decoder::wire(reader->root().as_struct(), "$");
    if (!structure) return std::unexpected(structure.error());
    return decoder.record(*root, *structure, "$", 0);
}

static Result<::cx::json::value> decode_path_impl(::cx::Bytes message,const schema::LayoutDocument& layout,
    std::string_view root_name,std::span<const PathElement> elements,Options options,
    PathError* path_error,WireQueryStats* stats) {
    Decoder decoder{layout,options,0,stats?&stats->visited_values:nullptr};
    auto path_failure=[&](PathErrorCode code,std::size_t element,ErrorCode native,
                         const std::string& path,std::string message) {
        if(path_error)*path_error=PathError{code,element};
        return Decoder::fail(native,path,std::move(message));
    };
    auto root=decoder.structure(root_name);
    if(!root)return Decoder::fail(ErrorCode::unknown_root,"$","Unknown root structure");
    auto reader=Decoder::wire(impl::Reader::parse(message,options.wire),"$");
    if(!reader)return std::unexpected(reader.error());
    auto initial=Decoder::wire(reader->root().as_struct(),"$");
    if(!initial)return std::unexpected(initial.error());
    auto entered=decoder.enter("$",0);
    if(!entered)return std::unexpected(entered.error());
    if(elements.empty())return decoder.record(*root,*initial,"$",0);

    const schema::StructureLayout* structure=root;
    std::optional<impl::StructReader> record=*initial;
    std::optional<impl::ListReader> list;
    const schema::ResolvedType* list_type=nullptr;
    std::string path="$";
    for(std::size_t i=0;i<elements.size();++i) {
        if(path_error)*path_error=PathError{PathErrorCode::decode_error,i};
        const bool last=i+1==elements.size();
        const auto depth=i+1;
        const schema::ResolvedType* type=nullptr;
        impl::PointerReader pointer;
        if(const auto* name=std::get_if<std::string>(&elements[i])) {
            path=detail::member_path(path,*name);
            auto count=decoder.enter(path,depth);if(!count)return std::unexpected(count.error());
            if(!record || !structure)return path_failure(PathErrorCode::wrong_kind,i,ErrorCode::type_mismatch,path,"Expected a structure");
            auto field=std::find_if(structure->fields.begin(),structure->fields.end(),[&](const auto& f){return f.name==*name;});
            if(field==structure->fields.end())return path_failure(PathErrorCode::unknown_field,i,ErrorCode::unknown_field,path,"Unknown field");
            if(field->discriminant) {
                if(!structure->discriminant_bit_offset)return Decoder::fail(ErrorCode::invalid_layout,path,"Missing union discriminator");
                auto tag=Decoder::wire(record->scalar<std::uint16_t>(*structure->discriminant_bit_offset),path);
                if(!tag)return std::unexpected(tag.error());
                if(*tag!=*field->discriminant)return path_failure(PathErrorCode::unknown_field,i,ErrorCode::unknown_field,path,"Union field is inactive");
            }
            type=&field->type;
            if(!type->is_pointer()) {
                if(!last)return path_failure(PathErrorCode::wrong_kind,i+1,ErrorCode::type_mismatch,path,"Scalar has no child fields");
                if(type->kind==W::void_)return Value(nullptr);
                if(field->storage!=Storage::data)return Decoder::fail(ErrorCode::invalid_layout,path,"Scalar field lacks storage");
                return decoder.read_scalar(*type,[&]<class U>() {
                    return record->scalar<U>(field->bit_offset,static_cast<U>(field->default_value.bits));
                },path);
            }
            if(field->storage!=Storage::pointer)return Decoder::fail(ErrorCode::invalid_layout,path,"Pointer field lacks storage");
            pointer=record->pointer(field->pointer_index);
            if(pointer.is_null()) {
                if(last)return decoder.defaults(*type,field->default_value,path,depth);
                return path_failure(PathErrorCode::missing_value,i+1,ErrorCode::type_mismatch,path,"Cannot traverse a null wire pointer");
            }
        } else {
            const auto index=std::get<std::size_t>(elements[i]);
            path=detail::index_path(path,index);
            auto count=decoder.enter(path,depth);if(!count)return std::unexpected(count.error());
            if(!list || !list_type || list_type->arguments.size()!=1)
                return path_failure(PathErrorCode::wrong_kind,i,ErrorCode::type_mismatch,path,"Expected a list");
            if(index>=list->size())return path_failure(PathErrorCode::out_of_range,i,ErrorCode::out_of_range,path,"List index is outside the list");
            type=&list_type->arguments.front();
            if(type->kind==W::structure) {
                auto next=Decoder::wire(list->structure(index),path);
                if(!next)return std::unexpected(next.error());
                structure=decoder.structure(type->declaration);
                if(!structure)return Decoder::fail(ErrorCode::invalid_layout,path,"Unknown list structure");
                record=*next;
                list.reset();
                if(last)return decoder.record(*structure,*record,path,depth);
                continue;
            }
            if(!type->is_pointer()) {
                if(!last)return path_failure(PathErrorCode::wrong_kind,i+1,ErrorCode::type_mismatch,path,"Scalar list element has no child fields");
                return decoder.read_scalar(*type,[&]<class U>() {return list->scalar<U>(index);},path);
            }
            auto next=Decoder::wire(list->pointer(index),path);
            if(!next)return std::unexpected(next.error());
            pointer=*next;
        }
        if(last)return decoder.pointer_value(*type,pointer,path,depth);
        if(pointer.is_null())return path_failure(PathErrorCode::missing_value,i+1,ErrorCode::type_mismatch,path,"Cannot traverse null pointer");
        if(type->kind==W::structure) {
            structure=decoder.structure(type->declaration);
            if(!structure)return Decoder::fail(ErrorCode::invalid_layout,path,"Unknown structure");
            auto next=Decoder::wire(pointer.as_struct(),path);
            if(!next)return std::unexpected(next.error());
            record=*next;list.reset();
        } else if(type->kind==W::list) {
            auto next=Decoder::wire(pointer.as_list(),path);
            if(!next)return std::unexpected(next.error());
            list=*next;list_type=type;record.reset();structure=nullptr;
        } else return path_failure(PathErrorCode::wrong_kind,i+1,ErrorCode::type_mismatch,path,"Selected value has no child fields");
    }
    return Decoder::fail(ErrorCode::type_mismatch,path,"Incomplete schema path");
}

Result<::cx::json::value> decode_path(::cx::Bytes message,const schema::LayoutDocument& layout,
    std::string_view root_name,std::span<const PathElement> elements,Options options) {
    return decode_path_impl(message,layout,root_name,elements,options,nullptr,nullptr);
}

std::expected<::cx::json::value,PathError> query_wire(
    ::cx::Bytes message,const schema::LayoutDocument& layout,
    std::string_view root_name,std::span<const PathElement> path,
    Options options,WireQueryStats* stats) {
    if(stats)stats->visited_values=0;
    PathError error{PathErrorCode::decode_error,0};
    auto result=decode_path_impl(message,layout,root_name,path,options,&error,stats);
    if(!result) {
        if(result.error().code==ErrorCode::limit || result.error().wire_code==impl::ErrorCode::limit)
            error.code=PathErrorCode::limit;
        return std::unexpected(error);
    }
    return std::move(*result);
}
Result<::cx::json::value> detail::decode_default(const schema::ResolvedType& type,
    const schema::DefaultValue& value,const schema::LayoutDocument& layout,Options options,
    std::string path,std::size_t depth){
    Decoder decoder{layout,options};
    auto entered=decoder.enter(path,depth);if(!entered)return std::unexpected(entered.error());
    return decoder.defaults(type,value,path,depth);
}
}
