# HTTP Multipart FormData Decoding (`cx/http/form_data.hpp`)

`cx::http::FormData` decodes `multipart/form-data` HTTP request payloads into an owned, bounded in-memory representation by composing `cx::http::MediaType`, `cx::http::ContentDisposition`, `cx::http::validate_boundary`, and `cx::http::parse_multipart`.

## Entry Points

Include `<cx/http/form_data.hpp>`:

- `parse_form_data(const Request& request, FormDataOptions options = {})`
- `parse_form_data(const Headers& headers, std::span<const std::byte> body, FormDataOptions options = {})`
- `parse_form_data(std::string_view content_type, std::span<const std::byte> body, FormDataOptions options = {})`

All overloads:

1. Require a single `Content-Type` header with media essence `multipart/form-data` and a single explicit `boundary` parameter (parsed via `MediaType::parse` and validated via `validate_boundary`).
2. Frame the body via `parse_multipart` with configured header, part, and payload bounds.
3. Parse each part's single `Content-Disposition` header via `ContentDisposition::parse` (requiring disposition type `form-data` and a `name` parameter) and optional `Content-Type` header via `MediaType::parse`.
4. Move each part's headers and binary payload (`std::vector<std::byte>`) into owned `FormEntry` objects without touching the filesystem or performing implicit text decoding.

## Single-Part and Single-Field Handling

For endpoints expecting a single value for a field name, use `FormData::only`, `FormData::only_text`, or `FormData::first`:

```cpp
auto form_res = cx::http::parse_form_data(request);
if (!form_res) {
    // Inspect form_res.error().code, part_index, media_error, multipart_error
}

const cx::http::FormData& form = *form_res;

// Single required UTF-8 field (fails with missing_field or duplicate_field):
auto title = form.only_text("title");

// Single optional binary or file entry:
if (const cx::http::FormEntry* avatar = form.first("avatar")) {
    std::span<const std::byte> raw = avatar->bytes();
    // avatar->filename, avatar->ascii_filename, avatar->ext_filename
}
```

Single-part requests (`part_count() == 1`) and empty multipart bodies with only a closing boundary (`part_count() == 0`, `empty() == true`) are both valid.

## Multi-Part and Repeated-Field Handling

Parts with the same `name` are grouped in order under a single `FormField` while preserving original wire part order via `part_index`, `entry_at_part(i)`, and `ordered_entries()`:

```cpp
// Iterate grouped repeated values for a field:
for (const cx::http::FormEntry& tag : form.values("tags")) {
    auto text = tag.to_utf8();
}

// Or validate all repeated values as UTF-8 in one call (empty vector if absent):
auto tags = form.text_values("tags");

// Iterate all uploaded files across all fields in wire order:
for (const cx::http::FormEntry* file : form.files()) {
    // ...
}

// Or all uploaded files for a specific repeated field:
for (const cx::http::FormEntry* photo : form.files("photos")) {
    // ...
}
```

## Binary Ownership and Explicit UTF-8 Conversion

- Every `FormEntry::body` is an owned `std::vector<std::byte>`. No automatic charset conversion or UTF-8 validation happens during `parse_form_data`.
- UTF-8 conversion occurs only when explicitly requested via `FormEntry::utf8_view`, `FormEntry::to_utf8`, `FormData::only_text`, or `FormData::text_values`.
- If the part specifies a `Content-Type` with a `charset` parameter other than `utf-8` / `utf8`, UTF-8 conversion fails with `FormDataErrorCode::unsupported_charset`. Invalid byte sequences fail with `FormDataErrorCode::invalid_utf8`. Setting `Utf8TextOptions::reject_nul = true` rejects `0x00` bytes with `FormDataErrorCode::nul_byte_not_allowed`, and `Utf8TextOptions::allow_files = false` rejects file parts with `FormDataErrorCode::unexpected_file_field`.

## Filename Metadata Safety

- `FormEntry::filename`, `ascii_filename`, `ext_filename`, and `ext_filename_language` are stored strictly as metadata strings.
- Decoding never constructs filesystem paths, normalizes path separators, creates temp files, or writes to disk.
- By default (`FormDataOptions::allow_empty_filename = true`), an empty `filename=""` (commonly sent by browsers for unselected `<input type="file">` controls) is preserved as an empty filename string with `is_file() == true`; set `allow_empty_filename = false` to reject it with `FormDataErrorCode::empty_filename`.

## Bounds and Typed Errors

`FormDataOptions` enforces limits on total request bytes (`max_total_bytes`), part count (`max_parts`), distinct field count (`max_fields`), repeated values per field (`max_values_per_field`), file count (`max_files`), field name length (`max_field_name_bytes`), per-field body size (`max_field_bytes`), per-file body size (`max_file_bytes`), combined payload size (`max_total_payload_bytes`), and part headers.

`FormDataError` reports a typed `FormDataErrorCode`, optional `part_index` and `field_name`, and preserves underlying `media_error` (`MediaError`) and `multipart_error` (`MultipartError`) causes.
