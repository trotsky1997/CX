// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_REGEX_BUILDING_MODULE
#include <cx/core/buffer.hpp>
#include <cx/core/result.hpp>
#include <cx/core/text.hpp>
#include <cx/regex.hpp>
#include <cstddef>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <variant>
#endif

namespace cx {

enum class CaptureProjectionErrorCode {
    invalid_utf8,
    invalid_range,
    invalid_utf8_boundary,
    invalid_match,
    capture_index_out_of_range,
    unmatched_capture,
};

struct CaptureProjectionError {
    CaptureProjectionErrorCode code;
    std::size_t capture_index = 0;
    bool has_capture_index = false;
    std::size_t byte_offset = 0;
    bool has_byte_offset = false;
    RegexCapture range{};
    bool has_range = false;
};

// Owns the extracted UTF-8 bytes for a single capture slot (0 = whole match,
// 1..N = capture groups) while preserving unmatched and matched-empty ranges.
// Note: cx::Regex and cx::RegexMatch in the visible regex API do not expose
// named capture metadata, so projections are indexed by capture slot only.
class ProjectedCapture {
    std::size_t index_ = 0;
    RegexCapture range_{};
    Buffer storage_{};

public:
    ProjectedCapture() noexcept = default;
    ProjectedCapture(std::size_t index, RegexCapture range, Buffer storage) noexcept;

    ProjectedCapture(const ProjectedCapture&) = delete;
    ProjectedCapture& operator=(const ProjectedCapture&) = delete;
    ProjectedCapture(ProjectedCapture&&) noexcept = default;
    ProjectedCapture& operator=(ProjectedCapture&&) noexcept = default;

    [[nodiscard]] ProjectedCapture clone() const;

    [[nodiscard]] std::size_t index() const noexcept { return index_; }
    [[nodiscard]] RegexCapture range() const noexcept { return range_; }
    [[nodiscard]] bool matched() const noexcept { return range_.matched; }
    [[nodiscard]] std::size_t begin() const noexcept { return range_.begin; }
    [[nodiscard]] std::size_t end() const noexcept { return range_.end; }
    [[nodiscard]] bool is_empty_match() const noexcept {
        return range_.matched && range_.begin == range_.end;
    }
    [[nodiscard]] std::size_t byte_size() const noexcept {
        return range_.matched ? storage_.size() : 0;
    }

    [[nodiscard]] std::optional<Bytes> bytes() const & noexcept;
    std::optional<Bytes> bytes() const && = delete;
    [[nodiscard]] std::optional<std::string_view> text() const & noexcept;
    std::optional<std::string_view> text() const && = delete;
    [[nodiscard]] std::optional<std::string> copy_text() const;

    [[nodiscard]] Result<Bytes, CaptureProjectionError> require_bytes() const &;
    Result<Bytes, CaptureProjectionError> require_bytes() const && = delete;
    [[nodiscard]] Result<std::string_view, CaptureProjectionError> require_text() const &;
    Result<std::string_view, CaptureProjectionError> require_text() const && = delete;
    [[nodiscard]] Result<Buffer, CaptureProjectionError> clone_bytes() const;
    [[nodiscard]] Result<std::string, CaptureProjectionError> require_copy_text() const;

    [[nodiscard]] Result<Bytes, CaptureProjectionError> slice_bytes(
        std::size_t offset, std::size_t length) const &;
    Result<Bytes, CaptureProjectionError> slice_bytes(
        std::size_t offset, std::size_t length) const && = delete;
    [[nodiscard]] Result<Buffer, CaptureProjectionError> extract_slice(
        std::size_t offset, std::size_t length) const;
    [[nodiscard]] Result<std::string_view, CaptureProjectionError> slice_text(
        std::size_t offset, std::size_t length) const &;
    Result<std::string_view, CaptureProjectionError> slice_text(
        std::size_t offset, std::size_t length) const && = delete;
};

// Owns extracted capture slices projected from a RegexMatch and caller-owned
// UTF-8 input so extracted captures outlive the caller's input buffer.
class CaptureProjection {
    ProjectedCapture whole_{};
    std::vector<ProjectedCapture> groups_{};

    CaptureProjection(ProjectedCapture whole, std::vector<ProjectedCapture> groups) noexcept;
    [[nodiscard]] static Result<CaptureProjection, CaptureProjectionError> extract_validated(
        const RegexMatch& match, std::string_view input);

public:
    CaptureProjection() noexcept = default;

    CaptureProjection(const CaptureProjection&) = delete;
    CaptureProjection& operator=(const CaptureProjection&) = delete;
    CaptureProjection(CaptureProjection&&) noexcept = default;
    CaptureProjection& operator=(CaptureProjection&&) noexcept = default;

    [[nodiscard]] static Result<CaptureProjection, CaptureProjectionError> extract(
        const RegexMatch& match, std::string_view input);
    [[nodiscard]] static Result<std::vector<CaptureProjection>, CaptureProjectionError> extract_all(
        const std::vector<RegexMatch>& matches, std::string_view input);
    [[nodiscard]] static Result<ProjectedCapture, CaptureProjectionError> extract_capture(
        RegexCapture capture, std::string_view input, std::size_t capture_index = 0);
    [[nodiscard]] static Result<Buffer, CaptureProjectionError> slice_utf8_bytes(
        std::string_view input, std::size_t begin, std::size_t end);

    [[nodiscard]] CaptureProjection clone() const;

    [[nodiscard]] std::size_t count() const noexcept { return 1u + groups_.size(); }
    [[nodiscard]] std::size_t group_count() const noexcept { return groups_.size(); }
    [[nodiscard]] const ProjectedCapture& whole() const & noexcept { return whole_; }
    const ProjectedCapture& whole() const && = delete;
    [[nodiscard]] const std::vector<ProjectedCapture>& groups() const & noexcept { return groups_; }
    const std::vector<ProjectedCapture>& groups() const && = delete;
    [[nodiscard]] const ProjectedCapture* find(std::size_t capture_index) const & noexcept;
    const ProjectedCapture* find(std::size_t) const && = delete;

    [[nodiscard]] Result<const ProjectedCapture*, CaptureProjectionError> at(
        std::size_t capture_index) const &;
    Result<const ProjectedCapture*, CaptureProjectionError> at(std::size_t) const && = delete;
    [[nodiscard]] Result<const ProjectedCapture*, CaptureProjectionError> require_matched(
        std::size_t capture_index) const &;
    Result<const ProjectedCapture*, CaptureProjectionError> require_matched(std::size_t) const && = delete;
    [[nodiscard]] Result<Bytes, CaptureProjectionError> capture_bytes(
        std::size_t capture_index) const &;
    Result<Bytes, CaptureProjectionError> capture_bytes(
        std::size_t capture_index) const && = delete;
    [[nodiscard]] Result<std::string_view, CaptureProjectionError> capture_text(
        std::size_t capture_index) const &;
    Result<std::string_view, CaptureProjectionError> capture_text(
        std::size_t capture_index) const && = delete;
    [[nodiscard]] Result<Buffer, CaptureProjectionError> clone_capture_bytes(
        std::size_t capture_index) const;
    [[nodiscard]] Result<std::string, CaptureProjectionError> copy_capture_text(
        std::size_t capture_index) const;
    [[nodiscard]] Result<Bytes, CaptureProjectionError> slice_bytes(
        std::size_t capture_index, std::size_t offset, std::size_t length) const &;
    Result<Bytes, CaptureProjectionError> slice_bytes(
        std::size_t capture_index, std::size_t offset, std::size_t length) const && = delete;
    [[nodiscard]] Result<std::string_view, CaptureProjectionError> slice_text(
        std::size_t capture_index, std::size_t offset, std::size_t length) const &;
    Result<std::string_view, CaptureProjectionError> slice_text(
        std::size_t capture_index, std::size_t offset, std::size_t length) const && = delete;
};

// The normal regex search path returns owned capture slices. Regex failures
// retain their existing category; projection failures retain boundary details.
using CaptureSearchError = std::variant<RegexError, CaptureProjectionError>;
[[nodiscard]] Result<std::optional<CaptureProjection>, CaptureSearchError>
search_captures(const Regex& regex, TextView input, std::size_t start = 0);

} // namespace cx
