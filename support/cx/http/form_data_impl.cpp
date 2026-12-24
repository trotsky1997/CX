// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include "cx/http/form_data.hpp"
#include "cx/http/multipart.hpp"
#endif

#include <algorithm>
#include <cstddef>
#include <expected>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace cx::http {
namespace {

[[nodiscard]] constexpr char ascii_lower(char ch) noexcept {
    if (ch >= 'A' && ch <= 'Z') {
        return static_cast<char>(ch - 'A' + 'a');
    }
    return ch;
}

[[nodiscard]] bool ascii_iequals(std::string_view lhs, std::string_view rhs) noexcept {
    if (lhs.size() != rhs.size()) {
        return false;
    }
    for (std::size_t i = 0; i < lhs.size(); ++i) {
        if (ascii_lower(lhs[i]) != ascii_lower(rhs[i])) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::vector<std::string> collect_header_values(
    const Headers& headers, std::string_view name) {
    std::vector<std::string> values;
    for(auto value:headers.all(name)) values.emplace_back(value);
    return values;
}

[[nodiscard]] FormDataErrorCode map_multipart_error(MultipartError error) noexcept {
    switch (error) {
    case MultipartError::invalid_boundary:
        return FormDataErrorCode::invalid_boundary;
    case MultipartError::invalid_content_type:
        return FormDataErrorCode::invalid_content_type;
    case MultipartError::input_too_large:
        return FormDataErrorCode::input_too_large;
    case MultipartError::output_too_large:
        return FormDataErrorCode::output_too_large;
    case MultipartError::too_many_parts:
        return FormDataErrorCode::too_many_parts;
    case MultipartError::missing_initial_boundary:
        return FormDataErrorCode::missing_initial_boundary;
    case MultipartError::missing_closing_boundary:
        return FormDataErrorCode::missing_closing_boundary;
    case MultipartError::unexpected_eof:
        return FormDataErrorCode::unexpected_eof;
    case MultipartError::invalid_line_ending:
        return FormDataErrorCode::invalid_line_ending;
    case MultipartError::invalid_header_name:
        return FormDataErrorCode::invalid_header_name;
    case MultipartError::invalid_header_value:
        return FormDataErrorCode::invalid_header_value;
    case MultipartError::invalid_header_syntax:
        return FormDataErrorCode::invalid_header_syntax;
    case MultipartError::too_many_part_headers:
        return FormDataErrorCode::too_many_part_headers;
    case MultipartError::part_header_too_large:
        return FormDataErrorCode::part_header_too_large;
    case MultipartError::total_headers_too_large:
        return FormDataErrorCode::total_headers_too_large;
    case MultipartError::part_body_too_large:
        return FormDataErrorCode::part_body_too_large;
    case MultipartError::total_body_too_large:
        return FormDataErrorCode::total_body_too_large;
    case MultipartError::preamble_not_allowed:
        return FormDataErrorCode::preamble_not_allowed;
    case MultipartError::epilogue_not_allowed:
        return FormDataErrorCode::epilogue_not_allowed;
    case MultipartError::invalid_content_disposition:
        return FormDataErrorCode::invalid_content_disposition;
    case MultipartError::boundary_collision:
        return FormDataErrorCode::boundary_collision;
    }
    return FormDataErrorCode::invalid_content_type;
}

[[nodiscard]] constexpr bool is_utf8_cont(unsigned char byte) noexcept {
    return byte >= 0x80u && byte <= 0xBFu;
}

[[nodiscard]] std::optional<FormDataErrorCode> validate_utf8_bytes(
    std::span<const std::byte> bytes,
    bool reject_nul) noexcept {
    std::size_t i = 0;
    while (i < bytes.size()) {
        const auto b0 = static_cast<unsigned char>(bytes[i]);
        if (b0 <= 0x7Fu) {
            if (reject_nul && b0 == 0x00u) {
                return FormDataErrorCode::nul_byte_not_allowed;
            }
            ++i;
            continue;
        }

        if (b0 >= 0xC2u && b0 <= 0xDFu) {
            if (i + 1 >= bytes.size()) {
                return FormDataErrorCode::invalid_utf8;
            }
            const auto b1 = static_cast<unsigned char>(bytes[i + 1]);
            if (!is_utf8_cont(b1)) {
                return FormDataErrorCode::invalid_utf8;
            }
            i += 2;
            continue;
        }

        if (b0 >= 0xE0u && b0 <= 0xEFu) {
            if (i + 2 >= bytes.size()) {
                return FormDataErrorCode::invalid_utf8;
            }
            const auto b1 = static_cast<unsigned char>(bytes[i + 1]);
            const auto b2 = static_cast<unsigned char>(bytes[i + 2]);
            if (b0 == 0xE0u) {
                if (b1 < 0xA0u || b1 > 0xBFu) {
                    return FormDataErrorCode::invalid_utf8;
                }
            } else if (b0 == 0xEDu) {
                if (b1 < 0x80u || b1 > 0x9Fu) {
                    return FormDataErrorCode::invalid_utf8;
                }
            } else if (!is_utf8_cont(b1)) {
                return FormDataErrorCode::invalid_utf8;
            }
            if (!is_utf8_cont(b2)) {
                return FormDataErrorCode::invalid_utf8;
            }
            i += 3;
            continue;
        }

        if (b0 >= 0xF0u && b0 <= 0xF4u) {
            if (i + 3 >= bytes.size()) {
                return FormDataErrorCode::invalid_utf8;
            }
            const auto b1 = static_cast<unsigned char>(bytes[i + 1]);
            const auto b2 = static_cast<unsigned char>(bytes[i + 2]);
            const auto b3 = static_cast<unsigned char>(bytes[i + 3]);
            if (b0 == 0xF0u) {
                if (b1 < 0x90u || b1 > 0xBFu) {
                    return FormDataErrorCode::invalid_utf8;
                }
            } else if (b0 == 0xF4u) {
                if (b1 < 0x80u || b1 > 0x8Fu) {
                    return FormDataErrorCode::invalid_utf8;
                }
            } else if (!is_utf8_cont(b1)) {
                return FormDataErrorCode::invalid_utf8;
            }
            if (!is_utf8_cont(b2) || !is_utf8_cont(b3)) {
                return FormDataErrorCode::invalid_utf8;
            }
            i += 4;
            continue;
        }

        return FormDataErrorCode::invalid_utf8;
    }
    return std::nullopt;
}

[[nodiscard]] Result<std::string, FormDataError> extract_multipart_boundary(
    std::string_view content_type,
    const MediaParseOptions& media_options) {
    if (content_type.empty()) {
        return std::unexpected(FormDataError{
            .code = FormDataErrorCode::missing_content_type,
        });
    }

    auto media_res = MediaType::parse(content_type, media_options);
    if (!media_res) {
        return std::unexpected(FormDataError{
            .code = FormDataErrorCode::invalid_content_type,
            .media_error = media_res.error(),
        });
    }

    if (!media_res->is("multipart", "form-data")) {
        return std::unexpected(FormDataError{
            .code = FormDataErrorCode::unsupported_media_type,
        });
    }

    auto boundaries = media_res->parameters("boundary");
    if (boundaries.empty()) {
        return std::unexpected(FormDataError{
            .code = FormDataErrorCode::missing_boundary,
        });
    }
    if (boundaries.size() > 1) {
        return std::unexpected(FormDataError{
            .code = FormDataErrorCode::invalid_boundary,
        });
    }

    const std::string_view boundary = boundaries.front();
    auto valid_res = validate_boundary(boundary);
    if (!valid_res) {
        return std::unexpected(FormDataError{
            .code = map_multipart_error(valid_res.error()),
            .multipart_error = valid_res.error(),
        });
    }

    return std::string(boundary);
}

} // namespace

std::string_view to_string(FormDataErrorCode code) noexcept {
    switch (code) {
    case FormDataErrorCode::missing_content_type:
        return "missing_content_type";
    case FormDataErrorCode::duplicate_content_type:
        return "duplicate_content_type";
    case FormDataErrorCode::invalid_content_type:
        return "invalid_content_type";
    case FormDataErrorCode::unsupported_media_type:
        return "unsupported_media_type";
    case FormDataErrorCode::missing_boundary:
        return "missing_boundary";
    case FormDataErrorCode::invalid_boundary:
        return "invalid_boundary";
    case FormDataErrorCode::input_too_large:
        return "input_too_large";
    case FormDataErrorCode::output_too_large:
        return "output_too_large";
    case FormDataErrorCode::too_many_parts:
        return "too_many_parts";
    case FormDataErrorCode::missing_initial_boundary:
        return "missing_initial_boundary";
    case FormDataErrorCode::missing_closing_boundary:
        return "missing_closing_boundary";
    case FormDataErrorCode::unexpected_eof:
        return "unexpected_eof";
    case FormDataErrorCode::invalid_line_ending:
        return "invalid_line_ending";
    case FormDataErrorCode::invalid_header_name:
        return "invalid_header_name";
    case FormDataErrorCode::invalid_header_value:
        return "invalid_header_value";
    case FormDataErrorCode::invalid_header_syntax:
        return "invalid_header_syntax";
    case FormDataErrorCode::too_many_part_headers:
        return "too_many_part_headers";
    case FormDataErrorCode::part_header_too_large:
        return "part_header_too_large";
    case FormDataErrorCode::total_headers_too_large:
        return "total_headers_too_large";
    case FormDataErrorCode::part_body_too_large:
        return "part_body_too_large";
    case FormDataErrorCode::total_body_too_large:
        return "total_body_too_large";
    case FormDataErrorCode::preamble_not_allowed:
        return "preamble_not_allowed";
    case FormDataErrorCode::epilogue_not_allowed:
        return "epilogue_not_allowed";
    case FormDataErrorCode::boundary_collision:
        return "boundary_collision";
    case FormDataErrorCode::missing_content_disposition:
        return "missing_content_disposition";
    case FormDataErrorCode::duplicate_content_disposition:
        return "duplicate_content_disposition";
    case FormDataErrorCode::invalid_content_disposition:
        return "invalid_content_disposition";
    case FormDataErrorCode::unsupported_disposition_type:
        return "unsupported_disposition_type";
    case FormDataErrorCode::missing_field_name:
        return "missing_field_name";
    case FormDataErrorCode::empty_field_name:
        return "empty_field_name";
    case FormDataErrorCode::field_name_too_large:
        return "field_name_too_large";
    case FormDataErrorCode::empty_filename:
        return "empty_filename";
    case FormDataErrorCode::duplicate_part_content_type:
        return "duplicate_part_content_type";
    case FormDataErrorCode::invalid_part_content_type:
        return "invalid_part_content_type";
    case FormDataErrorCode::too_many_fields:
        return "too_many_fields";
    case FormDataErrorCode::too_many_field_values:
        return "too_many_field_values";
    case FormDataErrorCode::too_many_files:
        return "too_many_files";
    case FormDataErrorCode::field_too_large:
        return "field_too_large";
    case FormDataErrorCode::file_too_large:
        return "file_too_large";
    case FormDataErrorCode::total_payload_too_large:
        return "total_payload_too_large";
    case FormDataErrorCode::missing_field:
        return "missing_field";
    case FormDataErrorCode::duplicate_field:
        return "duplicate_field";
    case FormDataErrorCode::unexpected_file_field:
        return "unexpected_file_field";
    case FormDataErrorCode::unsupported_charset:
        return "unsupported_charset";
    case FormDataErrorCode::invalid_utf8:
        return "invalid_utf8";
    case FormDataErrorCode::nul_byte_not_allowed:
        return "nul_byte_not_allowed";
    }
    return "unknown";
}

Result<std::string_view, FormDataError> FormDataEntry::utf8_view(
    const Utf8TextOptions& options) const& {
    if (!options.allow_files && is_file()) {
        return std::unexpected(FormDataError{
            .code = FormDataErrorCode::unexpected_file_field,
            .part_index = part_index,
            .field_name = name,
        });
    }

    if (content_type.has_value()) {
        if (auto cs = content_type->charset(); cs.has_value()) {
            if (!ascii_iequals(*cs, "utf-8") && !ascii_iequals(*cs, "utf8")) {
                return std::unexpected(FormDataError{
                    .code = FormDataErrorCode::unsupported_charset,
                    .part_index = part_index,
                    .field_name = name,
                });
            }
        }
    }

    if (auto err = validate_utf8_bytes(body, options.reject_nul); err.has_value()) {
        return std::unexpected(FormDataError{
            .code = *err,
            .part_index = part_index,
            .field_name = name,
        });
    }

    if (body.empty()) {
        return std::string_view{};
    }
    return std::string_view(reinterpret_cast<const char*>(body.data()), body.size());
}

Result<std::string, FormDataError> FormDataEntry::to_utf8(
    const Utf8TextOptions& options) const {
    auto view = utf8_view(options);
    if (!view) {
        return std::unexpected(view.error());
    }
    return std::string(*view);
}

bool FormData::contains(std::string_view name) const noexcept {
    return field_index_.find(name) != field_index_.end();
}

const FormField* FormData::field(std::string_view name) const& noexcept {
    const auto it = field_index_.find(name);
    if (it == field_index_.end()) {
        return nullptr;
    }
    return &fields_[it->second];
}

std::span<const FormDataEntry> FormData::values(std::string_view name) const& noexcept {
    const FormField* found = field(name);
    if (found == nullptr) {
        return {};
    }
    return found->entries;
}

const FormDataEntry* FormData::first(std::string_view name) const& noexcept {
    const FormField* found = field(name);
    if (found == nullptr || found->entries.empty()) {
        return nullptr;
    }
    return &found->entries.front();
}

Result<const FormDataEntry*, FormDataError> FormData::only(std::string_view name) const& {
    const FormField* found = field(name);
    if (found == nullptr || found->entries.empty()) {
        return std::unexpected(FormDataError{
            .code = FormDataErrorCode::missing_field,
            .field_name = std::string(name),
        });
    }
    if (found->entries.size() > 1) {
        return std::unexpected(FormDataError{
            .code = FormDataErrorCode::duplicate_field,
            .part_index = found->entries[1].part_index,
            .field_name = std::string(name),
        });
    }
    return &found->entries.front();
}

Result<std::string_view, FormDataError> FormData::only_text(
    std::string_view name,
    const Utf8TextOptions& options) const& {
    auto entry_res = only(name);
    if (!entry_res) {
        return std::unexpected(entry_res.error());
    }
    return (*entry_res)->utf8_view(options);
}

Result<std::vector<std::string_view>, FormDataError> FormData::text_values(
    std::string_view name,
    const Utf8TextOptions& options) const& {
    std::vector<std::string_view> out;
    const auto entries = values(name);
    out.reserve(entries.size());
    for (const auto& entry : entries) {
        auto view_res = entry.utf8_view(options);
        if (!view_res) {
            return std::unexpected(view_res.error());
        }
        out.push_back(*view_res);
    }
    return out;
}

std::vector<const FormDataEntry*> FormData::files() const& {
    std::vector<const FormDataEntry*> out;
    out.reserve(file_count_);
    for (const auto [field_idx, entry_idx] : part_locations_) {
        const FormDataEntry& entry = fields_[field_idx].entries[entry_idx];
        if (entry.is_file()) {
            out.push_back(&entry);
        }
    }
    return out;
}

std::vector<const FormDataEntry*> FormData::files(std::string_view name) const& {
    std::vector<const FormDataEntry*> out;
    for (const auto& entry : values(name)) {
        if (entry.is_file()) {
            out.push_back(&entry);
        }
    }
    return out;
}

std::vector<const FormDataEntry*> FormData::ordered_entries() const& {
    std::vector<const FormDataEntry*> out;
    out.reserve(part_locations_.size());
    for (const auto [field_idx, entry_idx] : part_locations_) {
        out.push_back(&fields_[field_idx].entries[entry_idx]);
    }
    return out;
}

const FormDataEntry* FormData::entry_at_part(std::size_t part_index) const& noexcept {
    if (part_index >= part_locations_.size()) {
        return nullptr;
    }
    const auto [field_idx, entry_idx] = part_locations_[part_index];
    return &fields_[field_idx].entries[entry_idx];
}

Result<FormData, FormDataError> parse_form_data(
    const Request& request,
    FormDataOptions options) {
    return parse_form_data(request.headers, request.body, std::move(options));
}

Result<FormData, FormDataError> parse_form_data(
    const Headers& headers,
    std::span<const std::byte> body,
    FormDataOptions options) {
    const auto ct_values = collect_header_values(headers, "content-type");
    if (ct_values.empty()) {
        return std::unexpected(FormDataError{
            .code = FormDataErrorCode::missing_content_type,
        });
    }
    if (ct_values.size() > 1) {
        return std::unexpected(FormDataError{
            .code = FormDataErrorCode::duplicate_content_type,
        });
    }
    return parse_form_data(ct_values.front(), body, std::move(options));
}

Result<FormData, FormDataError> parse_form_data(
    std::string_view content_type,
    std::span<const std::byte> body,
    FormDataOptions options) {
    auto boundary_res = extract_multipart_boundary(content_type, options.media_type);
    if (!boundary_res) {
        return std::unexpected(boundary_res.error());
    }

    MultipartOptions mp_options;
    mp_options.max_total_bytes = options.max_total_bytes;
    mp_options.max_parts = options.max_parts;
    mp_options.max_part_header_fields = options.max_part_header_fields;
    mp_options.max_part_header_bytes = options.max_part_header_bytes;
    mp_options.max_total_header_bytes = options.max_total_header_bytes;
    mp_options.max_part_body_bytes = std::max(options.max_field_bytes, options.max_file_bytes);
    mp_options.max_total_body_bytes = options.max_total_payload_bytes;
    mp_options.allow_preamble = options.allow_preamble;
    mp_options.allow_epilogue = options.allow_epilogue;
    mp_options.require_content_disposition = false;

    auto parts_res = parse_multipart(body, *boundary_res, mp_options);
    if (!parts_res) {
        return std::unexpected(FormDataError{
            .code = map_multipart_error(parts_res.error()),
            .multipart_error = parts_res.error(),
        });
    }

    FormData result;
    result.boundary_ = std::move(*boundary_res);
    result.part_locations_.reserve(parts_res->size());

    for (std::size_t i = 0; i < parts_res->size(); ++i) {
        Part& part = (*parts_res)[i];

        const auto cd_headers = collect_header_values(part.headers, "content-disposition");
        if (cd_headers.empty()) {
            return std::unexpected(FormDataError{
                .code = FormDataErrorCode::missing_content_disposition,
                .part_index = i,
            });
        }
        if (cd_headers.size() > 1) {
            return std::unexpected(FormDataError{
                .code = FormDataErrorCode::duplicate_content_disposition,
                .part_index = i,
            });
        }

        auto cd_res = ContentDisposition::parse(cd_headers.front(), options.content_disposition);
        if (!cd_res) {
            return std::unexpected(FormDataError{
                .code = FormDataErrorCode::invalid_content_disposition,
                .part_index = i,
                .media_error = cd_res.error(),
            });
        }

        if (!cd_res->is_form_data()) {
            return std::unexpected(FormDataError{
                .code = FormDataErrorCode::unsupported_disposition_type,
                .part_index = i,
            });
        }

        const auto name_params = cd_res->parameters("name");
        if (name_params.empty()) {
            return std::unexpected(FormDataError{
                .code = FormDataErrorCode::missing_field_name,
                .part_index = i,
            });
        }
        if (name_params.size() > 1) {
            return std::unexpected(FormDataError{
                .code = FormDataErrorCode::invalid_content_disposition,
                .part_index = i,
            });
        }

        const std::string_view name_sv = name_params.front();
        if (name_sv.empty() && !options.allow_empty_field_name) {
            return std::unexpected(FormDataError{
                .code = FormDataErrorCode::empty_field_name,
                .part_index = i,
            });
        }
        if (name_sv.size() > options.max_field_name_bytes) {
            return std::unexpected(FormDataError{
                .code = FormDataErrorCode::field_name_too_large,
                .part_index = i,
                .field_name = std::string(name_sv.substr(0, options.max_field_name_bytes)),
            });
        }

        const auto fn_opt = cd_res->filename();
        const auto ascii_fn_opt = cd_res->ascii_filename();
        const auto ext_fn_opt = cd_res->ext_filename();
        const auto ext_lang_opt = cd_res->ext_filename_language();
        const bool is_file = fn_opt.has_value() || ascii_fn_opt.has_value() || ext_fn_opt.has_value();

        if (!options.allow_empty_filename && is_file && (!fn_opt.has_value() || fn_opt->empty())) {
            return std::unexpected(FormDataError{
                .code = FormDataErrorCode::empty_filename,
                .part_index = i,
                .field_name = std::string(name_sv),
            });
        }

        std::optional<MediaType> part_media_type;
        const auto part_ct_headers = collect_header_values(part.headers, "content-type");
        if (part_ct_headers.size() > 1) {
            return std::unexpected(FormDataError{
                .code = FormDataErrorCode::duplicate_part_content_type,
                .part_index = i,
                .field_name = std::string(name_sv),
            });
        }
        if (part_ct_headers.size() == 1) {
            auto part_ct_res = MediaType::parse(part_ct_headers.front(), options.media_type);
            if (!part_ct_res) {
                return std::unexpected(FormDataError{
                    .code = FormDataErrorCode::invalid_part_content_type,
                    .part_index = i,
                    .media_error = part_ct_res.error(),
                    .field_name = std::string(name_sv),
                });
            }
            part_media_type = std::move(*part_ct_res);
        }

        if (is_file) {
            if (part.body.size() > options.max_file_bytes) {
                return std::unexpected(FormDataError{
                    .code = FormDataErrorCode::file_too_large,
                    .part_index = i,
                    .field_name = std::string(name_sv),
                });
            }
            if (result.file_count_ >= options.max_files) {
                return std::unexpected(FormDataError{
                    .code = FormDataErrorCode::too_many_files,
                    .part_index = i,
                    .field_name = std::string(name_sv),
                });
            }
        } else if (part.body.size() > options.max_field_bytes) {
            return std::unexpected(FormDataError{
                .code = FormDataErrorCode::field_too_large,
                .part_index = i,
                .field_name = std::string(name_sv),
            });
        }

        if (part.body.size() > options.max_total_payload_bytes - result.total_payload_bytes_) {
            return std::unexpected(FormDataError{
                .code = FormDataErrorCode::total_payload_too_large,
                .part_index = i,
                .field_name = std::string(name_sv),
            });
        }

        std::size_t field_idx = 0;
        const auto existing_it = result.field_index_.find(name_sv);
        if (existing_it == result.field_index_.end()) {
            if (result.fields_.size() >= options.max_fields) {
                return std::unexpected(FormDataError{
                    .code = FormDataErrorCode::too_many_fields,
                    .part_index = i,
                    .field_name = std::string(name_sv),
                });
            }
            if (options.max_values_per_field == 0) {
                return std::unexpected(FormDataError{
                    .code = FormDataErrorCode::too_many_field_values,
                    .part_index = i,
                    .field_name = std::string(name_sv),
                });
            }
            field_idx = result.fields_.size();
            std::string owned_name(name_sv);
            result.field_index_.emplace(owned_name, field_idx);
            result.fields_.push_back(FormField{
                .name = std::move(owned_name),
                .entries = {},
            });
        } else {
            field_idx = existing_it->second;
            if (result.fields_[field_idx].entries.size() >= options.max_values_per_field) {
                return std::unexpected(FormDataError{
                    .code = FormDataErrorCode::too_many_field_values,
                    .part_index = i,
                    .field_name = std::string(name_sv),
                });
            }
        }

        FormDataEntry entry;
        entry.name = std::string(name_sv);
        if (fn_opt.has_value()) {
            entry.filename = std::string(*fn_opt);
        }
        if (ascii_fn_opt.has_value()) {
            entry.ascii_filename = std::string(*ascii_fn_opt);
        }
        if (ext_fn_opt.has_value()) {
            entry.ext_filename = std::string(*ext_fn_opt);
        }
        if (ext_lang_opt.has_value()) {
            entry.ext_filename_language = std::string(*ext_lang_opt);
        }
        entry.content_type = std::move(part_media_type);
        entry.headers = std::move(part.headers);
        entry.body = std::move(part.body);
        entry.part_index = i;

        result.total_payload_bytes_ += entry.body.size();
        if (is_file) {
            ++result.file_count_;
        }

        const std::size_t entry_idx = result.fields_[field_idx].entries.size();
        result.fields_[field_idx].entries.push_back(std::move(entry));
        result.part_locations_.emplace_back(field_idx, entry_idx);
    }

    return result;
}

} // namespace cx::http
