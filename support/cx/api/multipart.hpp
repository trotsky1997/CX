// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/api/app.hpp>
#include <cx/api/errors.hpp>
#include <cx/api/parameters.hpp>
#include <cx/http/form_data.hpp>
#include <cx/http/form_model.hpp>
#include <cx/http/problem.hpp>
#include <cx/api/model_problem_fields.hpp>

#include <algorithm>
#include <cstddef>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace cx::api {
enum class MultipartFieldKind { text, file };
struct MultipartFieldSpec {
    std::string name;
    MultipartFieldKind kind = MultipartFieldKind::text;
    bool required = true;
    bool repeated = false;
    std::size_t max_count = 64;
    std::string description;
};
[[nodiscard]] inline MultipartFieldSpec multipart_text(
    std::string name, bool required = true, bool repeated = false, std::string description = {}) {
    return {std::move(name), MultipartFieldKind::text, required, repeated, 64, std::move(description)};
}
[[nodiscard]] inline MultipartFieldSpec multipart_file(
    std::string name, bool required = true, bool repeated = false, std::string description = {}) {
    return {std::move(name), MultipartFieldKind::file, required, repeated, 64, std::move(description)};
}
struct MultipartInputOptions {
    cx::http::FormDataOptions parse{};
    cx::http::Utf8TextOptions text{false, true};
    bool allow_unknown_fields = false;
};
struct MultipartInputError {
    unsigned status = 400;
    std::string code, field, message;
    std::optional<std::size_t> part_index;
    std::optional<cx::http::FormDataError> parser_error;
};
using MultipartModelError = std::variant<MultipartInputError, cx::http::FormModelError>;

namespace multipart_detail {
inline MultipartInputError failure(unsigned status, std::string code, std::string field,
    std::string message, std::optional<std::size_t> part = {}) {
    return {status, std::move(code), std::move(field), std::move(message), part, {}};
}
inline MultipartInputError from_parser(cx::http::FormDataError error) {
    using Code = cx::http::FormDataErrorCode;
    unsigned status = 400;
    switch (error.code) {
    case Code::missing_content_type: case Code::unsupported_media_type: case Code::unsupported_charset:
        status = 415; break;
    case Code::input_too_large: case Code::output_too_large: case Code::too_many_parts:
    case Code::too_many_part_headers: case Code::part_header_too_large: case Code::total_headers_too_large:
    case Code::part_body_too_large: case Code::total_body_too_large: case Code::field_name_too_large:
    case Code::too_many_fields: case Code::too_many_field_values: case Code::too_many_files:
    case Code::field_too_large: case Code::file_too_large: case Code::total_payload_too_large:
        status = 413; break;
    case Code::missing_field: case Code::duplicate_field: case Code::unexpected_file_field:
    case Code::empty_filename: case Code::invalid_utf8: case Code::nul_byte_not_allowed:
        status = 422; break;
    default: break;
    }
    if (error.media_error && (error.media_error->code == cx::http::MediaErrorCode::too_many_bytes ||
        error.media_error->code == cx::http::MediaErrorCode::too_many_params)) status = 413;
    auto result = failure(status, std::string(cx::http::to_string(error.code)),
        error.field_name, "Invalid multipart field or body", error.part_index);
    result.parser_error = std::move(error);
    return result;
}
inline std::optional<std::string> specification_error(std::span<const MultipartFieldSpec> fields) {
    for (std::size_t i = 0; i < fields.size(); ++i) {
        const auto& field = fields[i];
        if (field.name.empty() || field.name.find('\0') != field.name.npos || !cx::TextView::check(field.name))
            return "Multipart field names must be nonempty UTF-8";
        if (field.repeated && field.max_count == 0) return "Repeated multipart fields require a positive max_count";
        for (std::size_t j = 0; j < i; ++j)
            if (field.name == fields[j].name) return "Duplicate multipart field metadata";
    }
    return {};
}
inline std::string field_path(std::string_view name, std::optional<std::size_t> part) {
    if (!name.empty() && name.find('\0') == name.npos && cx::TextView::check(name))
        return "form." + std::string(name);
    return part ? "form.part[" + std::to_string(*part) + "]" : "form";
}
inline cx::http::Response problem(cx::http::Problem value) {
    auto response = cx::http::build_problem_response(value);
    if (response) return std::move(*response);
    cx::http::Response fallback; fallback.status = 500; fallback.reason = "Internal Server Error";
    return fallback;
}
} // namespace multipart_detail

struct UploadedFile {
    std::string field_name;
    // Metadata only. The helper never uses these strings as storage paths.
    std::optional<std::string> filename, ascii_filename, ext_filename, language;
    std::optional<cx::http::MediaType> content_type;
    cx::http::Headers headers;
    std::vector<std::byte> bytes;
    std::size_t part_index = 0;
};

class MultipartInput {
    cx::http::FormData data_;
    cx::http::Utf8TextOptions text_;
    static UploadedFile upload(const cx::http::FormDataEntry& entry) {
        return {entry.name, entry.filename, entry.ascii_filename, entry.ext_filename,
            entry.ext_filename_language, entry.content_type, entry.headers, entry.body, entry.part_index};
    }
public:
    explicit MultipartInput(cx::http::FormData data, cx::http::Utf8TextOptions text = {false, true})
        : data_(std::move(data)), text_(text) { text_.allow_files = false; }
    [[nodiscard]] const cx::http::FormData& data() const& noexcept { return data_; }
    const cx::http::FormData& data() const&& = delete;
    [[nodiscard]] std::expected<std::string, MultipartInputError> text(std::string_view name) const {
        auto value = data_.only_text(name, text_);
        if (!value) return std::unexpected(multipart_detail::from_parser(std::move(value.error())));
        return std::string(*value);
    }
    [[nodiscard]] std::expected<std::vector<std::string>, MultipartInputError> texts(std::string_view name) const {
        auto values = data_.text_values(name, text_);
        if (!values) return std::unexpected(multipart_detail::from_parser(std::move(values.error())));
        std::vector<std::string> out;
        for (const auto value : *values) out.emplace_back(value);
        return out;
    }
    template<class T>
    [[nodiscard]] std::expected<T, ParameterError> field(std::string_view name) const {
        const auto entries = data_.values(name);
        if (entries.empty()) return parse_parameter<T>({}, "form", name);
        if (entries.size() != 1)
            return std::unexpected(ParameterError{"form", std::string(name), "duplicate", "Field must occur once", {}});
        auto text = entries.front().utf8_view(text_);
        if (!text) return std::unexpected(ParameterError{"form", std::string(name),
            std::string(cx::http::to_string(text.error().code)), "Expected one UTF-8 text field", {}});
        return parse_parameter<T>(*text, "form", name);
    }
    [[nodiscard]] std::expected<UploadedFile, MultipartInputError> file(std::string_view name) const {
        const auto entry = data_.only(name);
        if (!entry) return std::unexpected(multipart_detail::from_parser(entry.error()));
        if (!(**entry).is_file()) return std::unexpected(multipart_detail::failure(422,
            "expected_file", std::string(name), "Expected an uploaded file", (**entry).part_index));
        return upload(**entry);
    }
    [[nodiscard]] std::expected<std::vector<UploadedFile>, MultipartInputError> files(std::string_view name) const {
        std::vector<UploadedFile> out;
        for (const auto& entry : data_.values(name)) {
            if (!entry.is_file()) return std::unexpected(multipart_detail::failure(422,
                "expected_file", std::string(name), "Expected uploaded files", entry.part_index));
            out.push_back(upload(entry));
        }
        return out;
    }
    // Existing FormModel conversion receives only decoded text entries. It
    // preserves that codec's string/no-coercion and duplicate grouping rules.
    template<class Model>
    [[nodiscard]] std::expected<Model, MultipartModelError> text_model(
        cx::http::FormModelOptions options = {}) const {
        std::vector<cx::http::QueryEntry> entries;
        for (const auto* entry : data_.ordered_entries()) {
            if (entry->is_file()) continue;
            auto text = entry->to_utf8(text_);
            if (!text) return std::unexpected(MultipartModelError{
                multipart_detail::from_parser(std::move(text.error()))});
            entries.push_back({entry->name, std::move(*text)});
        }
        const cx::http::Query query(std::move(entries));
        auto model = cx::http::decode_form_model<Model>(query, options);
        if (!model) return std::unexpected(MultipartModelError{std::move(model.error())});
        return std::move(*model);
    }
};

[[nodiscard]] inline std::expected<MultipartInput, MultipartInputError> read_multipart(
    const RequestContext& context, std::span<const MultipartFieldSpec> fields,
    MultipartInputOptions options = {}) {
    if (auto error = multipart_detail::specification_error(fields))
        return std::unexpected(multipart_detail::failure(500, "invalid_multipart_spec", {}, *error));
    options.text.allow_files = false;
    auto parsed = cx::http::parse_form_data(context.request(), options.parse);
    if (!parsed) return std::unexpected(multipart_detail::from_parser(std::move(parsed.error())));
    for (const auto& field : parsed->fields()) {
        const auto declaration = std::find_if(fields.begin(), fields.end(), [&](const auto& spec) { return spec.name == field.name; });
        if (declaration == fields.end() && !options.allow_unknown_fields)
            return std::unexpected(multipart_detail::failure(422, "unknown_field", field.name,
                "Multipart field is not declared"));
        const bool repeated = declaration != fields.end() && declaration->repeated;
        if (!repeated && field.size() > 1)
            return std::unexpected(multipart_detail::failure(422, "duplicate_field", field.name,
                "Multipart field must occur once"));
        if (repeated && field.size() > declaration->max_count)
            return std::unexpected(multipart_detail::failure(413, "too_many_field_values", field.name,
                "Multipart field exceeds its max_count"));
        for (const auto& entry : field.entries) {
            if (declaration != fields.end() && entry.is_file() != (declaration->kind == MultipartFieldKind::file))
                return std::unexpected(multipart_detail::failure(422,
                    entry.is_file() ? "unexpected_file" : "expected_file", field.name,
                    "Multipart field has the wrong text/file kind", entry.part_index));
            if (!entry.is_file()) {
                const auto text = entry.utf8_view(options.text);
                if (!text) return std::unexpected(multipart_detail::from_parser(text.error()));
            }
        }
    }
    for (const auto& field : fields)
        if (field.required && !parsed->contains(field.name))
            return std::unexpected(multipart_detail::failure(422, "missing_field", field.name,
                "Required multipart field is missing"));
    return MultipartInput(std::move(*parsed), options.text);
}

[[nodiscard]] inline cx::http::Response multipart_error_response(const MultipartInputError& error) {
    cx::http::Problem problem;
    problem.status = error.status;
    problem.title = error.status == 413 ? "Content Too Large" : error.status == 415 ? "Unsupported Media Type" :
        error.status == 422 ? "Unprocessable Content" : error.status >= 500 ? "Internal Server Error" : "Bad Request";
    if (error.status < 500) {
        auto message = error.message;
        if (error.part_index) message += " (part " + std::to_string(*error.part_index) + ")";
        problem.errors.push_back({multipart_detail::field_path(error.field, error.part_index),
            error.code, std::move(message)});
    }
    return multipart_detail::problem(std::move(problem));
}
[[nodiscard]] inline cx::http::Response multipart_error_response(const MultipartModelError& error) {
    if (const auto* input = std::get_if<MultipartInputError>(&error)) return multipart_error_response(*input);
    const auto& model = std::get<cx::http::FormModelError>(error);
    cx::http::Problem problem;
    problem.status = model.kind() == cx::http::FormModelErrorCode::size_limit ? 413 :
        model.kind() == cx::http::FormModelErrorCode::media_type ? 415 :
        model.kind() == cx::http::FormModelErrorCode::header ? 400 : 422;
    if (const auto* query = model.query_error())
        if (*query == cx::http::QueryError::input_too_large || *query == cx::http::QueryError::too_many_fields ||
            *query == cx::http::QueryError::decoded_budget_exceeded || *query == cx::http::QueryError::output_budget_exceeded)
            problem.status = 413;
    problem.title = problem.status == 413 ? "Content Too Large" : problem.status == 415 ? "Unsupported Media Type" :
        problem.status == 400 ? "Bad Request" : "Unprocessable Content";
    if (const auto* validation = model.validation_error())
        detail::append_model_validation(problem,*validation,"form");
    if (problem.errors.empty()) problem.errors.push_back({"form", std::string(model.code()), std::string(model.message())});
    return multipart_detail::problem(std::move(problem));
}

[[nodiscard]] inline cx::json::value multipart_schema(
    std::span<const MultipartFieldSpec> fields, const MultipartInputOptions& options = {}) {
    using cx::json::array; using cx::json::object;
    object properties; array required;
    for (const auto& field : fields) {
        object item{{"type", "string"}, {"x-cx-max-bytes",
            field.kind == MultipartFieldKind::file ? options.parse.max_file_bytes : options.parse.max_field_bytes}};
        if (field.kind == MultipartFieldKind::file) item["format"] = "binary";
        if (field.repeated) {
            auto maximum = std::min({field.max_count, options.parse.max_values_per_field, options.parse.max_parts});
            if (field.kind == MultipartFieldKind::file) maximum = std::min(maximum, options.parse.max_files);
            item = object{{"type", "array"}, {"items", std::move(item)}, {"maxItems", maximum}};
            if (field.required) item["minItems"] = 1;
        }
        if (!field.description.empty()) item["description"] = field.description;
        properties[field.name] = std::move(item);
        if (field.required) required.emplace_back(field.name);
    }
    object schema{{"type", "object"}, {"properties", std::move(properties)},
        {"additionalProperties", options.allow_unknown_fields},
        {"x-cx-max-body-bytes", options.parse.max_total_bytes}, {"x-cx-max-parts", options.parse.max_parts},
        {"x-cx-max-files", options.parse.max_files}};
    if (!required.empty()) schema["required"] = std::move(required);
    return schema;
}

template<class F, class Application>
std::expected<void, AppError> add_multipart(Application& app, RouteSpec spec,
    std::vector<MultipartFieldSpec> fields, F&& callable, MultipartInputOptions options = {}) {
    if (auto error = multipart_detail::specification_error(fields))
        return std::unexpected(AppError{AppErrorCode::invalid_metadata, *error, {}});
    spec.request_body = BodySpec{"multipart/form-data", multipart_schema(fields, options), true};
    if (spec.responses.empty()) spec.responses.push_back({200, "Success", {}});
    for (const auto status : {400u, 413u, 415u, 422u, 500u})
        if (std::none_of(spec.responses.begin(), spec.responses.end(), [=](const auto& response) { return response.status == status; }))
            spec.responses.push_back({status, status==500?"Internal Server Error":"Invalid multipart input",
                BodySpec{"application/problem+json", parameter_problem_schema(), true}});
    auto handler = [fields = std::move(fields), options,
        function = std::make_shared<std::decay_t<F>>(std::forward<F>(callable))](const RequestContext& context) -> cx::http::Response {
        try {
            auto input = read_multipart(context, fields, options);
            if (!input) return multipart_error_response(input.error());
            if constexpr (std::is_invocable_r_v<cx::http::Response, F&, const RequestContext&, MultipartInput>)
                return std::invoke(*function, context, std::move(*input));
            else {
                static_assert(std::is_invocable_r_v<cx::http::Response, F&, MultipartInput>,
                    "Multipart handler must return Response and take (Context, MultipartInput) or (MultipartInput)");
                return std::invoke(*function, std::move(*input));
            }
        } catch (const HttpError& error) {
            return http_error_response(error);
        } catch (...) {
            return internal_error_response();
        }
    };
    return app.add(std::move(spec), std::move(handler));
}
} // namespace cx::api
