// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "capnp_model_schema.hpp"
#include "capnp_dynamic_write.hpp"
#include "capnp_dynamic_read.hpp"

namespace cx::model::capnp::schema {
dynamic::Result<::cx::json::value> apply_model_aliases(
    const ::cx::json::value& input, const ModelDescription& description);

// Uses the model's explicit schema and stable field ordinals. The description
// must own a complete document; aliases are resolved before native encoding.
dynamic::Result<::cx::Buffer> encode_model_with_aliases(
    const ::cx::json::value& input, const ModelDescription& description,
    std::string_view root, dynamic::Options options = {});

// Owning typed descriptor binding. The root, schema, compiled layout and
// root alias map are produced together, ready for repeated local encodes.
struct TypedModelBinding {
    std::string root;
    Document document;
    LayoutDocument layout;
    std::map<std::string,std::string> alias_to_field;
};

template<class T,class... O>
std::expected<TypedModelBinding,std::vector<ModelFieldError>>
bind_model_fields(ModelOptions model,O... supplied) {
    auto description=describe_model_fields<T>(model,std::move(supplied)...);
    if(!description.document || !description.errors.empty())
        return std::unexpected(std::move(description.errors));
    auto layout=layout_document(*description.document);
    if(!layout)
        return std::unexpected(std::vector<ModelFieldError>{{"",std::move(layout.error())}});
    return TypedModelBinding{std::string(model.name),std::move(*description.document),
                             std::move(*layout),std::move(description.alias_to_field)};
}

// Bind explicit same-file model descriptions together; dependencies describe
// named struct/list fields rather than inferring C++ object layout.
inline std::expected<TypedModelBinding,std::vector<ModelFieldError>>
bind_model_descriptions(ModelDescription root, std::vector<ModelDescription> dependencies,
                        std::vector<Declaration> enumerations = {}) {
    using Errors=std::vector<ModelFieldError>;
    auto valid=[](const ModelDescription& description) {
        return description.document && description.errors.empty() &&
            description.document->declarations.size()==1 &&
            description.document->declarations.front().kind==Kind::structure;
    };
    auto failure=[](std::string message) {
        return std::unexpected(Errors{{"",Error{{},std::move(message)}}});
    };
    if(!root.errors.empty())return std::unexpected(std::move(root.errors));
    if(!valid(root))return failure("root must describe one structure");
    std::string name=root.document->declarations.front().name;
    std::map<std::string,std::set<std::string>> nullable;
    nullable.emplace(name,std::move(root.nullable_fields));
    for(auto& dependency:dependencies) {
        if(!dependency.errors.empty())return std::unexpected(std::move(dependency.errors));
        if(!valid(dependency))return failure("dependency must describe one structure");
        if(dependency.document->file_id!=root.document->file_id)
            return failure("model dependency must use the same file ID");
        // Only root aliases are implemented by the typed codec.
        if(!dependency.alias_to_field.empty())
            return failure("nested model aliases are not supported");
        nullable.emplace(dependency.document->declarations.front().name,std::move(dependency.nullable_fields));
        root.document->declarations.push_back(std::move(dependency.document->declarations.front()));
    }
    for(auto& enumeration:enumerations) {
        if(enumeration.kind!=Kind::enumeration)return failure("expected an enum declaration");
        root.document->declarations.push_back(std::move(enumeration));
    }
    auto layout=layout_document(*root.document);
    if(!layout)return std::unexpected(Errors{{"",std::move(layout.error())}});
    for(const auto& structure:layout->structures) {
        auto fields=nullable.find(structure.name);
        if(fields==nullable.end())continue;
        for(const auto& field:structure.fields)
            if(fields->second.contains(field.name) && !field.type.is_pointer())
                return std::unexpected(Errors{{field.name,Error{field.location,
                    "optional field requires a pointer wire type or explicit presence"}}});
    }
    return TypedModelBinding{std::move(name),std::move(*root.document),std::move(*layout),
                             std::move(root.alias_to_field)};
}

dynamic::Result<::cx::json::value> apply_model_aliases(
    const ::cx::json::value& input, const TypedModelBinding& binding);

dynamic::Result<::cx::Buffer> encode_model_with_aliases(
    const ::cx::json::value& input, const TypedModelBinding& binding,
    dynamic::Options options = {});

// Preserve typed model validation details separately from native codec errors.
using TypedValueCodecError = std::variant<::cx::model::impl::validation_error,dynamic::Error>;

template<class T>
std::expected<::cx::Buffer,TypedValueCodecError> encode_typed_model(
    const T& model, const TypedModelBinding& binding,
    ::cx::model::impl::options model_options = {}, dynamic::Options wire_options = {}) {
    auto json=::cx::model::impl::dump(model,model_options);
    if(!json)return std::unexpected(TypedValueCodecError{std::move(json.error())});
    auto encoded=encode_model_with_aliases(*json,binding,wire_options);
    if(!encoded)return std::unexpected(TypedValueCodecError{std::move(encoded.error())});
    return std::move(*encoded);
}

// T is the explicitly selected consumer model; validation is performed after
// owning native decoding rather than inferring C++ layout from wire offsets.
template<class T>
std::expected<T,TypedValueCodecError> decode_typed_model(
    ::cx::Bytes bytes, const TypedModelBinding& binding,
    ::cx::model::impl::options model_options = {}, dynamic::Options wire_options = {}) {
    auto json=dynamic::decode(bytes,binding.layout,binding.root,wire_options);
    if(!json)return std::unexpected(TypedValueCodecError{std::move(json.error())});
    auto decoded=::cx::model::impl::validate<T>(*json,model_options);
    if(!decoded)return std::unexpected(TypedValueCodecError{std::move(decoded.error())});
    return std::move(*decoded);
}
// Packing is explicit transport framing; the typed value and schema semantics
// remain the same as for the ordinary frame.
template<class T>
std::expected<::cx::Buffer,TypedValueCodecError> encode_packed_typed_model(
    const T& model, const TypedModelBinding& binding,
    ::cx::model::impl::options model_options = {}, dynamic::Options wire_options = {}) {
    auto ordinary=encode_typed_model(model,binding,model_options,wire_options);
    if(!ordinary)return std::unexpected(std::move(ordinary.error()));
    auto packed=impl::pack(ordinary->bytes(),wire_options.wire);
    if(!packed)return std::unexpected(TypedValueCodecError{dynamic::Error{
        dynamic::ErrorCode::wire_error,"$",std::string(packed.error().message),packed.error().kind}});
    return std::move(*packed);
}

template<class T>
std::expected<T,TypedValueCodecError> decode_packed_typed_model(
    ::cx::Bytes bytes, const TypedModelBinding& binding,
    ::cx::model::impl::options model_options = {}, dynamic::Options wire_options = {}) {
    auto ordinary=impl::unpack(bytes,wire_options.wire);
    if(!ordinary)return std::unexpected(TypedValueCodecError{dynamic::Error{
        dynamic::ErrorCode::wire_error,"$",std::string(ordinary.error().message),ordinary.error().kind}});
    return decode_typed_model<T>(ordinary->bytes(),binding,model_options,wire_options);
}

// Owns the descriptor layout and incomplete transport bytes.  Each successful
// next() yields an owning model; a model validation failure consumes only its
// complete frame. Empty next() means no complete frame is currently available.
template<class T>
class TypedModelSequence {
    TypedModelBinding binding_;
    impl::FrameDecoder decoder_;
    ::cx::model::impl::options model_options_;
    dynamic::Options wire_options_;
    static TypedValueCodecError transport_error(const impl::Error& error) {
        return dynamic::Error{dynamic::ErrorCode::wire_error,"$",
            std::string(error.message),error.kind};
    }
public:
    explicit TypedModelSequence(TypedModelBinding binding, bool packed = false,
        ::cx::model::impl::options model_options = {}, dynamic::Options wire_options = {})
        : binding_(std::move(binding)),decoder_(packed,wire_options.wire),
          model_options_(model_options),wire_options_(wire_options) {}

    std::expected<void,TypedValueCodecError> feed(::cx::Bytes bytes) {
        auto result=decoder_.feed(bytes);
        if(!result)return std::unexpected(transport_error(result.error()));
        return {};
    }

    std::expected<void,TypedValueCodecError> finish_input() {
        auto result=decoder_.finish_input();
        if(!result)return std::unexpected(transport_error(result.error()));
        return {};
    }

    std::expected<std::optional<T>,TypedValueCodecError> next() {
        auto frame=decoder_.next();
        if(!frame)return std::unexpected(transport_error(frame.error()));
        if(!*frame)return std::optional<T>{};
        auto value=decode_typed_model<T>((*frame)->bytes(),binding_,model_options_,wire_options_);
        if(!value)return std::unexpected(std::move(value.error()));
        return std::optional<T>(std::in_place,std::move(*value));
    }

    std::size_t buffered_bytes() const noexcept {return decoder_.buffered_bytes();}
};

}
