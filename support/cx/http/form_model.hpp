// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/core/model.hpp>
#include <cx/core/prelude.hpp>
#include <cx/http/exchange.hpp>
#include <cx/http/form.hpp>
#include <cx/http/query.hpp>

#include <algorithm>
#include <cstddef>
#include <expected>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>
#endif

namespace cx::http {

/// Configuration options for decoding URL-encoded form fields into cx::model types.
struct FormModelOptions {
    FormOptions form{};
    cx::model::options model{};
    std::size_t max_json_bytes = 128u * 1024u;
    bool valueless_as_null = true;
};

/// High-level error categories for URL-encoded form model decoding.
enum class FormModelErrorCode {
    header,
    media_type,
    size_limit,
    query,
    validation,
};

/// Operation stage where a form-to-model decoding failure occurred.
enum class FormModelOperation {
    decode_form,
    validate_utf8,
    build_json,
    validate_json,
};

/// Error returned by form model decoding, preserving FormError alternatives and cx::model::validation_error.
class FormModelError {
public:
    using Cause = std::variant<
        FormHeaderError,
        FormMediaError,
        FormSizeError,
        QueryError,
        cx::model::validation_error>;

    [[nodiscard]] static FormModelError from_form_error(
        FormError error,
        FormModelOperation op = FormModelOperation::decode_form) {
        return std::visit(
            [op](auto&& alt) -> FormModelError {
                return FormModelError(Cause(std::forward<decltype(alt)>(alt)), op);
            },
            std::move(error));
    }

    [[nodiscard]] static FormModelError header_failure(
        FormHeaderError error,
        FormModelOperation op = FormModelOperation::decode_form) {
        return FormModelError(Cause(std::move(error)), op);
    }

    [[nodiscard]] static FormModelError media_failure(
        FormMediaError error,
        FormModelOperation op = FormModelOperation::decode_form) {
        return FormModelError(Cause(std::move(error)), op);
    }

    [[nodiscard]] static FormModelError size_failure(
        FormSizeError error,
        FormModelOperation op = FormModelOperation::build_json) noexcept {
        return FormModelError(Cause(error), op);
    }

    [[nodiscard]] static FormModelError query_failure(
        QueryError error,
        FormModelOperation op = FormModelOperation::validate_utf8) noexcept {
        return FormModelError(Cause(error), op);
    }

    [[nodiscard]] static FormModelError validation_failure(
        cx::model::validation_error error,
        FormModelOperation op = FormModelOperation::validate_json) noexcept {
        return FormModelError(Cause(std::move(error)), op);
    }

    [[nodiscard]] constexpr FormModelErrorCode kind() const noexcept {
        if (std::holds_alternative<FormHeaderError>(cause_))
            return FormModelErrorCode::header;
        if (std::holds_alternative<FormMediaError>(cause_))
            return FormModelErrorCode::media_type;
        if (std::holds_alternative<FormSizeError>(cause_))
            return FormModelErrorCode::size_limit;
        if (std::holds_alternative<QueryError>(cause_))
            return FormModelErrorCode::query;
        return FormModelErrorCode::validation;
    }

    [[nodiscard]] constexpr FormModelOperation operation_id() const noexcept { return operation_; }

    [[nodiscard]] constexpr std::string_view domain() const noexcept { return "cx.http.form_model"; }

    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (kind()) {
        case FormModelErrorCode::header:
            return "cx.http.form_model.header_error";
        case FormModelErrorCode::media_type:
            return "cx.http.form_model.media_type_error";
        case FormModelErrorCode::size_limit:
            return "cx.http.form_model.size_limit";
        case FormModelErrorCode::query:
            return "cx.http.form_model.query_error";
        case FormModelErrorCode::validation:
            return "cx.http.form_model.validation_failed";
        }
        return "cx.http.form_model.unknown";
    }

    [[nodiscard]] constexpr std::string_view operation() const noexcept {
        switch (operation_) {
        case FormModelOperation::decode_form:
            return "http::decode_form";
        case FormModelOperation::validate_utf8:
            return "http::validate_form_utf8";
        case FormModelOperation::build_json:
            return "http::form_to_json";
        case FormModelOperation::validate_json:
            return "model::validate_json";
        }
        return "";
    }

    [[nodiscard]] constexpr std::string_view message() const noexcept {
        if (const auto* hdr = std::get_if<FormHeaderError>(&cause_)) {
            if (!hdr->detail.empty()) {
                return hdr->detail;
            }
            return to_string(hdr->code);
        }
        if (const auto* media = std::get_if<FormMediaError>(&cause_)) {
            if (!media->detail.empty()) {
                return media->detail;
            }
            return to_string(media->code);
        }
        if (const auto* sz = std::get_if<FormSizeError>(&cause_)) {
            switch (sz->code) {
            case FormSizeErrorCode::header_too_large:
                return "Form headers exceed max_header_bytes";
            case FormSizeErrorCode::input_too_large:
                return "Form input exceeds max_input_bytes";
            case FormSizeErrorCode::output_too_large:
                return "Serialized form JSON exceeds max_json_bytes";
            case FormSizeErrorCode::too_many_fields:
                return "Form exceeds max_fields";
            }
            return "Form size limit exceeded";
        }
        if (const auto* q = std::get_if<QueryError>(&cause_)) {
            switch (*q) {
            case QueryError::invalid_percent_encoding:
                return "Invalid percent-encoding in form payload";
            case QueryError::invalid_utf8:
                return "Invalid UTF-8 in form field";
            case QueryError::nul_byte:
                return "NUL byte in form field";
            case QueryError::input_too_large:
                return "Form input exceeds max_input_bytes";
            case QueryError::too_many_fields:
                return "Form exceeds max_fields";
            case QueryError::decoded_budget_exceeded:
                return "Decoded form fields exceed max_decoded_bytes";
            case QueryError::output_budget_exceeded:
                return "Form output budget exceeded";
            }
            return "Form query error";
        }
        return "Form model validation failed";
    }

    [[nodiscard]] constexpr const Cause& cause() const noexcept { return cause_; }

    [[nodiscard]] constexpr bool is_form_error() const noexcept {
        return kind() != FormModelErrorCode::validation;
    }

    [[nodiscard]] constexpr bool is_validation_error() const noexcept {
        return kind() == FormModelErrorCode::validation;
    }

    [[nodiscard]] std::optional<FormError> as_form_error() const {
        if (const auto* hdr = std::get_if<FormHeaderError>(&cause_))
            return FormError(*hdr);
        if (const auto* media = std::get_if<FormMediaError>(&cause_))
            return FormError(*media);
        if (const auto* sz = std::get_if<FormSizeError>(&cause_))
            return FormError(*sz);
        if (const auto* q = std::get_if<QueryError>(&cause_))
            return FormError(*q);
        return std::nullopt;
    }

    [[nodiscard]] constexpr const FormHeaderError* header_error() const noexcept {
        return std::get_if<FormHeaderError>(&cause_);
    }

    [[nodiscard]] constexpr const FormMediaError* media_error() const noexcept {
        return std::get_if<FormMediaError>(&cause_);
    }

    [[nodiscard]] constexpr const FormSizeError* size_error() const noexcept {
        return std::get_if<FormSizeError>(&cause_);
    }

    [[nodiscard]] constexpr const QueryError* query_error() const noexcept {
        return std::get_if<QueryError>(&cause_);
    }

    [[nodiscard]] constexpr const cx::model::validation_error* validation_error() const noexcept {
        return std::get_if<cx::model::validation_error>(&cause_);
    }

private:
    FormModelError(Cause cause, FormModelOperation op) noexcept
        : cause_(std::move(cause)), operation_(op) {}

    Cause cause_;
    FormModelOperation operation_;
};

[[nodiscard]] inline std::string_view to_string(FormModelErrorCode code) noexcept {
    switch (code) {
    case FormModelErrorCode::header: return "header";
    case FormModelErrorCode::media_type: return "media_type";
    case FormModelErrorCode::size_limit: return "size_limit";
    case FormModelErrorCode::query: return "query";
    case FormModelErrorCode::validation: return "validation";
    }
    return "unknown";
}

[[nodiscard]] inline std::string_view to_string(FormModelOperation op) noexcept {
    switch (op) {
    case FormModelOperation::decode_form: return "decode_form";
    case FormModelOperation::validate_utf8: return "validate_utf8";
    case FormModelOperation::build_json: return "build_json";
    case FormModelOperation::validate_json: return "validate_json";
    }
    return "unknown";
}

[[nodiscard]] inline std::string describe(const FormModelError& error) {
    if (auto form_err = error.as_form_error()) {
        return std::string(error.operation()) + ": " + describe(*form_err);
    }
    return std::string(error.operation()) + ": " + std::string(error.message());
}

namespace detail {

[[nodiscard]] inline std::optional<QueryError> validate_utf8_no_nul(std::string_view sv) noexcept {
    if (sv.find('\0') != std::string_view::npos) {
        return QueryError::nul_byte;
    }
    std::size_t i = 0;
    const std::size_t n = sv.size();
    while (i < n) {
        const auto b0 = static_cast<unsigned char>(sv[i]);
        if (b0 <= 0x7Fu) {
            ++i;
            continue;
        }
        if (b0 >= 0xC2u && b0 <= 0xDFu) {
            if (i + 1 >= n) {
                return QueryError::invalid_utf8;
            }
            const auto b1 = static_cast<unsigned char>(sv[i + 1]);
            if (b1 < 0x80u || b1 > 0xBFu) {
                return QueryError::invalid_utf8;
            }
            i += 2;
            continue;
        }
        if (b0 >= 0xE0u && b0 <= 0xEFu) {
            if (i + 2 >= n) {
                return QueryError::invalid_utf8;
            }
            const auto b1 = static_cast<unsigned char>(sv[i + 1]);
            const auto b2 = static_cast<unsigned char>(sv[i + 2]);
            if (b0 == 0xE0u) {
                if (b1 < 0xA0u || b1 > 0xBFu || b2 < 0x80u || b2 > 0xBFu) {
                    return QueryError::invalid_utf8;
                }
            } else if (b0 == 0xEDu) {
                if (b1 < 0x80u || b1 > 0x9Fu || b2 < 0x80u || b2 > 0xBFu) {
                    return QueryError::invalid_utf8;
                }
            } else {
                if (b1 < 0x80u || b1 > 0xBFu || b2 < 0x80u || b2 > 0xBFu) {
                    return QueryError::invalid_utf8;
                }
            }
            i += 3;
            continue;
        }
        if (b0 >= 0xF0u && b0 <= 0xF4u) {
            if (i + 3 >= n) {
                return QueryError::invalid_utf8;
            }
            const auto b1 = static_cast<unsigned char>(sv[i + 1]);
            const auto b2 = static_cast<unsigned char>(sv[i + 2]);
            const auto b3 = static_cast<unsigned char>(sv[i + 3]);
            if (b0 == 0xF0u) {
                if (b1 < 0x90u || b1 > 0xBFu || b2 < 0x80u || b2 > 0xBFu || b3 < 0x80u || b3 > 0xBFu) {
                    return QueryError::invalid_utf8;
                }
            } else if (b0 == 0xF4u) {
                if (b1 < 0x80u || b1 > 0x8Fu || b2 < 0x80u || b2 > 0xBFu || b3 < 0x80u || b3 > 0xBFu) {
                    return QueryError::invalid_utf8;
                }
            } else {
                if (b1 < 0x80u || b1 > 0xBFu || b2 < 0x80u || b2 > 0xBFu || b3 < 0x80u || b3 > 0xBFu) {
                    return QueryError::invalid_utf8;
                }
            }
            i += 4;
            continue;
        }
        return QueryError::invalid_utf8;
    }
    return std::nullopt;
}

[[nodiscard]] inline Result<void, FormSizeError> append_sv(
    std::string& out,
    std::string_view sv,
    std::size_t limit) {
    if (sv.size() > limit || out.size() > limit - sv.size()) {
        constexpr std::size_t kMax = std::numeric_limits<std::size_t>::max();
        const std::size_t actual = (out.size() > kMax - sv.size())
            ? kMax
            : (out.size() + sv.size());
        return std::unexpected(FormSizeError{
            FormSizeErrorCode::output_too_large,
            actual,
            limit});
    }
    out.append(sv);
    return {};
}

[[nodiscard]] inline Result<void, FormSizeError> append_char(
    std::string& out,
    char ch,
    std::size_t limit) {
    if (limit == 0u || out.size() >= limit) {
        constexpr std::size_t kMax = std::numeric_limits<std::size_t>::max();
        const std::size_t actual = (out.size() == kMax) ? kMax : (out.size() + 1u);
        return std::unexpected(FormSizeError{
            FormSizeErrorCode::output_too_large,
            actual,
            limit});
    }
    out.push_back(ch);
    return {};
}

[[nodiscard]] inline Result<void, FormSizeError> append_json_string(
    std::string& out,
    std::string_view sv,
    std::size_t limit) {
    static constexpr char kHex[] = "0123456789abcdef";
    if (auto res = append_char(out, '"', limit); !res) {
        return res;
    }
    std::size_t clean_start = 0;
    for (std::size_t i = 0; i < sv.size(); ++i) {
        const auto b = static_cast<unsigned char>(sv[i]);
        std::string_view escaped;
        char unicode_buf[6]{'\\', 'u', '0', '0', '0', '0'};
        if (b == static_cast<unsigned char>('"')) {
            escaped = "\\\"";
        } else if (b == static_cast<unsigned char>('\\')) {
            escaped = "\\\\";
        } else if (b == static_cast<unsigned char>('\b')) {
            escaped = "\\b";
        } else if (b == static_cast<unsigned char>('\f')) {
            escaped = "\\f";
        } else if (b == static_cast<unsigned char>('\n')) {
            escaped = "\\n";
        } else if (b == static_cast<unsigned char>('\r')) {
            escaped = "\\r";
        } else if (b == static_cast<unsigned char>('\t')) {
            escaped = "\\t";
        } else if (b < 0x20u) {
            unicode_buf[4] = kHex[(b >> 4u) & 0x0Fu];
            unicode_buf[5] = kHex[b & 0x0Fu];
            escaped = std::string_view(unicode_buf, sizeof(unicode_buf));
        } else {
            continue;
        }
        if (i > clean_start) {
            if (auto res = append_sv(out, sv.substr(clean_start, i - clean_start), limit); !res) {
                return res;
            }
        }
        if (auto res = append_sv(out, escaped, limit); !res) {
            return res;
        }
        clean_start = i + 1;
    }
    if (clean_start < sv.size()) {
        if (auto res = append_sv(out, sv.substr(clean_start), limit); !res) {
            return res;
        }
    }
    return append_char(out, '"', limit);
}

[[nodiscard]] inline Result<void, FormSizeError> append_json_value(
    std::string& out,
    std::optional<std::string_view> value,
    bool valueless_as_null,
    std::size_t limit) {
    if (!value.has_value()) {
        return append_sv(out, valueless_as_null ? std::string_view{"null"} : std::string_view{"\"\""}, limit);
    }
    return append_json_string(out, *value, limit);
}

struct GroupedFormField {
    std::string_view key;
    std::vector<std::optional<std::string_view>> values;
};

} // namespace detail

/// Builds a bounded JSON object string from decoded Query entries without coercing strings.
[[nodiscard]] inline Result<std::string, FormModelError> query_to_json(
    const Query& query,
    const FormModelOptions& options = {}) {
    const auto& entries = query.entries();
    if (entries.size() > options.form.max_fields) {
        return std::unexpected(FormModelError::size_failure(
            FormSizeError{
                FormSizeErrorCode::too_many_fields,
                entries.size(),
                options.form.max_fields},
            FormModelOperation::build_json));
    }

    std::size_t decoded_bytes = 0;
    std::vector<detail::GroupedFormField> groups;
    groups.reserve(entries.size());
    std::map<std::string_view, std::size_t> index_by_key;

    for (const auto& entry : entries) {
        if (auto err = detail::validate_utf8_no_nul(entry.key)) {
            return std::unexpected(FormModelError::query_failure(
                *err,
                FormModelOperation::validate_utf8));
        }
        if (entry.key.size() > options.form.max_decoded_bytes ||
            decoded_bytes > options.form.max_decoded_bytes - entry.key.size()) {
            return std::unexpected(FormModelError::query_failure(
                QueryError::decoded_budget_exceeded,
                FormModelOperation::build_json));
        }
        decoded_bytes += entry.key.size();

        std::optional<std::string_view> val_view;
        if (entry.value.has_value()) {
            if (auto err = detail::validate_utf8_no_nul(*entry.value)) {
                return std::unexpected(FormModelError::query_failure(
                    *err,
                    FormModelOperation::validate_utf8));
            }
            if (entry.value->size() > options.form.max_decoded_bytes ||
                decoded_bytes > options.form.max_decoded_bytes - entry.value->size()) {
                return std::unexpected(FormModelError::query_failure(
                    QueryError::decoded_budget_exceeded,
                    FormModelOperation::build_json));
            }
            decoded_bytes += entry.value->size();
            val_view = std::string_view(*entry.value);
        }

        const std::string_view key_view(entry.key);
        const auto [it, inserted] = index_by_key.emplace(key_view, groups.size());
        if (inserted) {
            detail::GroupedFormField field;
            field.key = key_view;
            field.values.push_back(val_view);
            groups.push_back(std::move(field));
        } else {
            groups[it->second].values.push_back(val_view);
        }
    }

    std::string json;
    const std::size_t hint = (decoded_bytes <= (std::numeric_limits<std::size_t>::max() - 2u) / 2u)
        ? (decoded_bytes * 2u + 2u)
        : options.max_json_bytes;
    json.reserve(std::min(options.max_json_bytes, hint));

    if (auto res = detail::append_char(json, '{', options.max_json_bytes); !res) {
        return std::unexpected(FormModelError::size_failure(res.error(), FormModelOperation::build_json));
    }
    for (std::size_t i = 0; i < groups.size(); ++i) {
        if (i > 0) {
            if (auto res = detail::append_char(json, ',', options.max_json_bytes); !res) {
                return std::unexpected(FormModelError::size_failure(res.error(), FormModelOperation::build_json));
            }
        }
        if (auto res = detail::append_json_string(json, groups[i].key, options.max_json_bytes); !res) {
            return std::unexpected(FormModelError::size_failure(res.error(), FormModelOperation::build_json));
        }
        if (auto res = detail::append_char(json, ':', options.max_json_bytes); !res) {
            return std::unexpected(FormModelError::size_failure(res.error(), FormModelOperation::build_json));
        }
        if (groups[i].values.size() == 1u) {
            if (auto res = detail::append_json_value(
                    json, groups[i].values[0], options.valueless_as_null, options.max_json_bytes); !res) {
                return std::unexpected(FormModelError::size_failure(res.error(), FormModelOperation::build_json));
            }
        } else {
            if (auto res = detail::append_char(json, '[', options.max_json_bytes); !res) {
                return std::unexpected(FormModelError::size_failure(res.error(), FormModelOperation::build_json));
            }
            for (std::size_t j = 0; j < groups[i].values.size(); ++j) {
                if (j > 0) {
                    if (auto res = detail::append_char(json, ',', options.max_json_bytes); !res) {
                        return std::unexpected(FormModelError::size_failure(res.error(), FormModelOperation::build_json));
                    }
                }
                if (auto res = detail::append_json_value(
                        json, groups[i].values[j], options.valueless_as_null, options.max_json_bytes); !res) {
                    return std::unexpected(FormModelError::size_failure(res.error(), FormModelOperation::build_json));
                }
            }
            if (auto res = detail::append_char(json, ']', options.max_json_bytes); !res) {
                return std::unexpected(FormModelError::size_failure(res.error(), FormModelOperation::build_json));
            }
        }
    }
    if (auto res = detail::append_char(json, '}', options.max_json_bytes); !res) {
        return std::unexpected(FormModelError::size_failure(res.error(), FormModelOperation::build_json));
    }
    return json;
}

/// Builds a bounded JSON object string from decoded Form entries without coercing strings.
[[nodiscard]] inline Result<std::string, FormModelError> form_to_json(
    const Form& form,
    const FormModelOptions& options = {}) {
    return query_to_json(form.query(), options);
}

namespace detail {

struct FormFieldShape { bool array=false; bool nullable=false; };

inline FormFieldShape form_field_shape(const cx::json::value& descriptor) {
    FormFieldShape shape;
    if(!descriptor.is<cx::json::object>()) return shape;
    const auto& fields=descriptor.as<cx::json::object>();
    if(const auto type=fields.find("type");type!=fields.end() && type->second.is<std::string>()) {
        const auto& name=type->second.as<std::string>();
        shape.array=name=="array";
        shape.nullable=name=="null";
    }
    if(const auto alternatives=fields.find("anyOf");
       alternatives!=fields.end() && alternatives->second.is<cx::json::array>())
        for(const auto& branch:alternatives->second.as<cx::json::array>()) {
            const auto part=form_field_shape(branch);
            shape.array=shape.array || part.array;
            shape.nullable=shape.nullable || part.nullable;
        }
    return shape;
}

inline void form_array_value(cx::json::value& value,FormFieldShape shape) {
    if(!shape.array || value.is<cx::json::array>() ||
       (shape.nullable && value.is<std::nullptr_t>())) return;
    cx::json::array items;
    items.push_back(std::move(value));
    value=std::move(items);
}

inline void project_form_shape(cx::json::value& payload,const cx::json::value& schema) {
    if(!payload.is<cx::json::object>() || !schema.is<cx::json::object>()) return;
    auto& fields=payload.as<cx::json::object>();
    const auto& description=schema.as<cx::json::object>();
    if(const auto properties=description.find("properties");
       properties!=description.end() && properties->second.is<cx::json::object>()) {
        for(const auto& [name,descriptor]:properties->second.as<cx::json::object>()) {
            const auto shape=form_field_shape(descriptor);
            auto existing=fields.find(name);
            if(existing==fields.end()) {
                // Form omission expresses an absent optional value. Leave declared
                // model defaults and required nonnullable fields to the model codec.
                if(shape.nullable && descriptor.is<cx::json::object>() &&
                   !descriptor.as<cx::json::object>().contains("default"))
                    fields.emplace(name,nullptr);
                continue;
            }
            form_array_value(existing->second,shape);
        }
    } else if(const auto additional=description.find("additionalProperties");
              additional!=description.end() && additional->second.is<cx::json::object>()) {
        const auto shape=form_field_shape(additional->second);
        for(auto& [name,value]:fields) form_array_value(value,shape);
    }
}

} // namespace detail

/// Validates and decodes an existing Query into Model via bounded JSON and cx::model::validate_json.
template <class Model>
[[nodiscard]] inline Result<Model, FormModelError> decode_form_model(
    const Query& query,
    const FormModelOptions& options = {}) {
    auto json_payload = query_to_json(query, options);
    if (!json_payload) {
        return std::unexpected(std::move(json_payload.error()));
    }

    cx::model::options model_options = options.model;
    model_options.max_bytes = options.max_json_bytes;

    // query_to_json remains the generic wire projection. A typed form also
    // knows the declared field shapes, even when only one value was submitted.
    if(auto form_value=cx::json::parse(*json_payload);form_value) {
        detail::project_form_shape(*form_value,cx::model::schema<Model>(model_options));
        *json_payload=cx::json::stringify(*form_value);
        if(json_payload->size()>options.max_json_bytes)
            return std::unexpected(FormModelError::size_failure(
                FormSizeError{FormSizeErrorCode::output_too_large,json_payload->size(),options.max_json_bytes},
                FormModelOperation::build_json));
    }
    auto parsed = cx::model::validate_json<Model>(*json_payload, model_options);
    if (!parsed) {
        return std::unexpected(FormModelError::validation_failure(
            std::move(parsed.error()),
            FormModelOperation::validate_json));
    }
    return std::move(*parsed);
}

/// Validates and decodes an existing Form into Model via bounded JSON and cx::model::validate_json.
template <class Model>
[[nodiscard]] inline Result<Model, FormModelError> decode_form_model(
    const Form& form,
    const FormModelOptions& options = {}) {
    return decode_form_model<Model>(form.query(), options);
}

/// Parses a TextView URL-encoded form payload and validates it into Model.
template <class Model>
[[nodiscard]] inline Result<Model, FormModelError> parse_form_model(
    TextView input,
    const FormModelOptions& options = {}) {
    auto parsed = Form::parse(input, options.form);
    if (!parsed) {
        return std::unexpected(FormModelError::from_form_error(
            std::move(parsed.error()),
            FormModelOperation::decode_form));
    }
    return decode_form_model<Model>(*parsed, options);
}

/// Parses a UTF-8 URL-encoded form payload and validates it into Model.
template <class Model>
[[nodiscard]] inline Result<Model, FormModelError> parse_form_model_utf8(
    std::string_view input,
    const FormModelOptions& options = {}) {
    auto parsed = Form::parse_utf8(input, options.form);
    if (!parsed) {
        return std::unexpected(FormModelError::from_form_error(
            std::move(parsed.error()),
            FormModelOperation::decode_form));
    }
    return decode_form_model<Model>(*parsed, options);
}

/// Validates Content-Type, decodes a URL-encoded byte body, and validates it into Model.
template <class Model>
[[nodiscard]] inline Result<Model, FormModelError> decode_form_model_body(
    std::span<const std::byte> body,
    std::optional<std::string_view> content_type,
    const FormModelOptions& options = {}) {
    auto decoded = decode_form_body(body, content_type, options.form);
    if (!decoded) {
        return std::unexpected(FormModelError::from_form_error(
            std::move(decoded.error()),
            FormModelOperation::decode_form));
    }
    return decode_form_model<Model>(*decoded, options);
}

/// Validates Content-Type, decodes a URL-encoded string body, and validates it into Model.
template <class Model>
[[nodiscard]] inline Result<Model, FormModelError> decode_form_model_body(
    std::string_view body,
    std::optional<std::string_view> content_type,
    const FormModelOptions& options = {}) {
    auto decoded = decode_form_body(body, content_type, options.form);
    if (!decoded) {
        return std::unexpected(FormModelError::from_form_error(
            std::move(decoded.error()),
            FormModelOperation::decode_form));
    }
    return decode_form_model<Model>(*decoded, options);
}

/// Decodes an HTTP Request's URL-encoded form body using its Content-Type header(s) and validates Model.
template <class Model>
[[nodiscard]] inline Result<Model, FormModelError> decode_form_model(
    const Request& request,
    const FormModelOptions& options = {}) {
    const auto content_types = request.headers.all("content-type");
    std::vector<FormHeaderView> ct_headers;
    ct_headers.reserve(content_types.size());
    for (const auto& value : content_types) {
        ct_headers.push_back(FormHeaderView{"content-type", value});
    }
    auto decoded = decode_form_request(
        request,
        std::span<const FormHeaderView>(ct_headers),
        options.form);
    if (!decoded) {
        return std::unexpected(FormModelError::from_form_error(
            std::move(decoded.error()),
            FormModelOperation::decode_form));
    }
    return decode_form_model<Model>(*decoded, options);
}

/// Decodes an HTTP Request's URL-encoded form body using an explicit Content-Type and validates Model.
template <class Model>
[[nodiscard]] inline Result<Model, FormModelError> decode_form_model(
    const Request& request,
    std::optional<std::string_view> content_type,
    const FormModelOptions& options = {}) {
    auto decoded = decode_form_request(request, content_type, options.form);
    if (!decoded) {
        return std::unexpected(FormModelError::from_form_error(
            std::move(decoded.error()),
            FormModelOperation::decode_form));
    }
    return decode_form_model<Model>(*decoded, options);
}

/// Decodes an HTTP Request's URL-encoded form body using explicit header views and validates Model.
template <class Model>
[[nodiscard]] inline Result<Model, FormModelError> decode_form_model(
    const Request& request,
    std::span<const FormHeaderView> headers,
    const FormModelOptions& options = {}) {
    auto decoded = decode_form_request(request, headers, options.form);
    if (!decoded) {
        return std::unexpected(FormModelError::from_form_error(
            std::move(decoded.error()),
            FormModelOperation::decode_form));
    }
    return decode_form_model<Model>(*decoded, options);
}

} // namespace cx::http
