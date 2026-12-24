// SPDX-License-Identifier: Apache-2.0
#include <cx/regex/capture_projection.hpp>
#include <memory>
#include <utility>

namespace cx {
namespace {

bool is_continuation_byte(unsigned char byte) noexcept {
    return (byte & 0xc0u) == 0x80u;
}

bool is_utf8_boundary(std::string_view input, std::size_t index) noexcept {
    return index <= input.size() &&
           (index == input.size() || !is_continuation_byte(static_cast<unsigned char>(input[index])));
}

bool is_utf8_boundary(const Buffer& buf, std::size_t index) noexcept {
    if (index > buf.size()) {
        return false;
    }
    if (index == buf.size()) {
        return true;
    }
    const auto* ptr = std::to_address(buf.bytes().begin());
    return !is_continuation_byte(std::to_integer<unsigned char>(ptr[index]));
}

CaptureProjectionError make_utf8_error(std::size_t offset) noexcept {
    return CaptureProjectionError{
        CaptureProjectionErrorCode::invalid_utf8, 0, false, offset, true, {}, false};
}

std::optional<CaptureProjectionError> validate_utf8(std::string_view input) noexcept {
    auto checked = TextView::check(input);
    if (!checked) return make_utf8_error(checked.error().byte_offset());
    return std::nullopt;
}

Buffer copy_to_buffer(std::string_view slice) {
    Buffer buf = Buffer::with_size(slice.size());
    if (!slice.empty()) {
        auto it = buf.bytes().begin();
        for (char ch : slice) {
            *it++ = static_cast<std::byte>(static_cast<unsigned char>(ch));
        }
    }
    return buf;
}

std::string_view buffer_as_text(const Buffer& buf) noexcept {
    if (buf.empty()) {
        return {};
    }
    const auto bytes = buf.bytes();
    return std::string_view{
        reinterpret_cast<const char*>(std::to_address(bytes.begin())),
        buf.size(),
    };
}

CaptureProjectionError make_unmatched_error(std::size_t index, RegexCapture range) noexcept {
    return CaptureProjectionError{
        CaptureProjectionErrorCode::unmatched_capture, index, true, 0, false, range, true};
}

Result<ProjectedCapture, CaptureProjectionError> extract_validated_capture(
    RegexCapture capture, std::string_view input, std::size_t capture_index, bool has_capture_index) {
    if (!capture.matched) {
        return ProjectedCapture{capture_index, capture, Buffer{}};
    }
    if (capture.begin > capture.end || capture.end > input.size()) {
        const std::size_t bad_offset = capture.begin > capture.end ? capture.begin : capture.end;
        return std::unexpected(CaptureProjectionError{
            CaptureProjectionErrorCode::invalid_range,
            capture_index,
            has_capture_index,
            bad_offset,
            true,
            capture,
            true,
        });
    }
    if (!is_utf8_boundary(input, capture.begin)) {
        return std::unexpected(CaptureProjectionError{
            CaptureProjectionErrorCode::invalid_utf8_boundary,
            capture_index,
            has_capture_index,
            capture.begin,
            true,
            capture,
            true,
        });
    }
    if (!is_utf8_boundary(input, capture.end)) {
        return std::unexpected(CaptureProjectionError{
            CaptureProjectionErrorCode::invalid_utf8_boundary,
            capture_index,
            has_capture_index,
            capture.end,
            true,
            capture,
            true,
        });
    }
    const std::string_view slice = input.substr(capture.begin, capture.end - capture.begin);
    return ProjectedCapture{capture_index, capture, copy_to_buffer(slice)};
}

} // namespace

ProjectedCapture::ProjectedCapture(std::size_t index, RegexCapture range, Buffer storage) noexcept
    : index_(index), range_(range), storage_(std::move(storage)) {}

ProjectedCapture ProjectedCapture::clone() const {
    return ProjectedCapture{index_, range_, storage_.clone()};
}

std::optional<Bytes> ProjectedCapture::bytes() const & noexcept {
    if (!range_.matched) {
        return std::nullopt;
    }
    return storage_.bytes();
}

std::optional<std::string_view> ProjectedCapture::text() const & noexcept {
    if (!range_.matched) {
        return std::nullopt;
    }
    return buffer_as_text(storage_);
}

std::optional<std::string> ProjectedCapture::copy_text() const {
    auto tv = text();
    if (!tv) {
        return std::nullopt;
    }
    return std::string{*tv};
}

Result<Bytes, CaptureProjectionError> ProjectedCapture::require_bytes() const & {
    if (!range_.matched) {
        return std::unexpected(make_unmatched_error(index_, range_));
    }
    return storage_.bytes();
}

Result<std::string_view, CaptureProjectionError> ProjectedCapture::require_text() const & {
    if (!range_.matched) {
        return std::unexpected(make_unmatched_error(index_, range_));
    }
    return buffer_as_text(storage_);
}

Result<Buffer, CaptureProjectionError> ProjectedCapture::clone_bytes() const {
    if (!range_.matched) {
        return std::unexpected(make_unmatched_error(index_, range_));
    }
    return storage_.clone();
}

Result<std::string, CaptureProjectionError> ProjectedCapture::require_copy_text() const {
    auto tv = require_text();
    if (!tv) {
        return std::unexpected(tv.error());
    }
    return std::string{*tv};
}

Result<Bytes, CaptureProjectionError> ProjectedCapture::slice_bytes(
    std::size_t offset, std::size_t length) const & {
    if (!range_.matched) {
        return std::unexpected(make_unmatched_error(index_, range_));
    }
    if (offset > storage_.size() || length > storage_.size() - offset) {
        return std::unexpected(CaptureProjectionError{
            CaptureProjectionErrorCode::invalid_range,
            index_,
            true,
            offset,
            true,
            range_,
            true,
        });
    }
    return storage_.bytes().subspan(offset, length);
}

Result<Buffer, CaptureProjectionError> ProjectedCapture::extract_slice(
    std::size_t offset, std::size_t length) const {
    auto sub = slice_bytes(offset, length);
    if (!sub) {
        return std::unexpected(sub.error());
    }
    return Buffer::copy(*sub);
}

Result<std::string_view, CaptureProjectionError> ProjectedCapture::slice_text(
    std::size_t offset, std::size_t length) const & {
    if (!range_.matched) {
        return std::unexpected(make_unmatched_error(index_, range_));
    }
    if (offset > storage_.size() || length > storage_.size() - offset) {
        return std::unexpected(CaptureProjectionError{
            CaptureProjectionErrorCode::invalid_range,
            index_,
            true,
            offset,
            true,
            range_,
            true,
        });
    }
    if (!is_utf8_boundary(storage_, offset)) {
        return std::unexpected(CaptureProjectionError{
            CaptureProjectionErrorCode::invalid_utf8_boundary,
            index_,
            true,
            offset,
            true,
            range_,
            true,
        });
    }
    if (!is_utf8_boundary(storage_, offset + length)) {
        return std::unexpected(CaptureProjectionError{
            CaptureProjectionErrorCode::invalid_utf8_boundary,
            index_,
            true,
            offset + length,
            true,
            range_,
            true,
        });
    }
    return buffer_as_text(storage_).substr(offset, length);
}

CaptureProjection::CaptureProjection(
    ProjectedCapture whole, std::vector<ProjectedCapture> groups) noexcept
    : whole_(std::move(whole)), groups_(std::move(groups)) {}

Result<CaptureProjection, CaptureProjectionError> CaptureProjection::extract_validated(
    const RegexMatch& match, std::string_view input) {
    auto whole = extract_validated_capture(match.whole, input, 0, true);
    if (!whole) {
        return std::unexpected(whole.error());
    }

    std::vector<ProjectedCapture> groups;
    groups.reserve(match.groups.size());
    for (std::size_t i = 0; i < match.groups.size(); ++i) {
        const std::size_t capture_index = i + 1u;
        const RegexCapture group = match.groups[i];
        if (!match.whole.matched && group.matched) {
            return std::unexpected(CaptureProjectionError{
                CaptureProjectionErrorCode::invalid_match,
                capture_index,
                true,
                0,
                false,
                group,
                true,
            });
        }
        auto projected = extract_validated_capture(group, input, capture_index, true);
        if (!projected) {
            return std::unexpected(projected.error());
        }
        groups.push_back(std::move(*projected));
    }

    return CaptureProjection{std::move(*whole), std::move(groups)};
}

Result<CaptureProjection, CaptureProjectionError> CaptureProjection::extract(
    const RegexMatch& match, std::string_view input) {
    if (auto utf8_err = validate_utf8(input)) {
        return std::unexpected(*utf8_err);
    }
    return extract_validated(match, input);
}

Result<std::vector<CaptureProjection>, CaptureProjectionError> CaptureProjection::extract_all(
    const std::vector<RegexMatch>& matches, std::string_view input) {
    if (auto utf8_err = validate_utf8(input)) {
        return std::unexpected(*utf8_err);
    }
    std::vector<CaptureProjection> projections;
    projections.reserve(matches.size());
    for (const auto& match : matches) {
        auto projected = extract_validated(match, input);
        if (!projected) {
            return std::unexpected(projected.error());
        }
        projections.push_back(std::move(*projected));
    }
    return projections;
}

Result<ProjectedCapture, CaptureProjectionError> CaptureProjection::extract_capture(
    RegexCapture capture, std::string_view input, std::size_t capture_index) {
    if (auto utf8_err = validate_utf8(input)) {
        return std::unexpected(*utf8_err);
    }
    return extract_validated_capture(capture, input, capture_index, true);
}

Result<Buffer, CaptureProjectionError> CaptureProjection::slice_utf8_bytes(
    std::string_view input, std::size_t begin, std::size_t end) {
    if (auto utf8_err = validate_utf8(input)) {
        return std::unexpected(*utf8_err);
    }
    auto cap = extract_validated_capture(RegexCapture{begin, end, true}, input, 0, false);
    if (!cap) {
        return std::unexpected(cap.error());
    }
    return cap->clone_bytes();
}

CaptureProjection CaptureProjection::clone() const {
    std::vector<ProjectedCapture> cloned_groups;
    cloned_groups.reserve(groups_.size());
    for (const auto& group : groups_) {
        cloned_groups.push_back(group.clone());
    }
    return CaptureProjection{whole_.clone(), std::move(cloned_groups)};
}

const ProjectedCapture* CaptureProjection::find(std::size_t capture_index) const & noexcept {
    if (capture_index == 0u) {
        return &whole_;
    }
    const std::size_t group_idx = capture_index - 1u;
    if (group_idx >= groups_.size()) {
        return nullptr;
    }
    return &groups_[group_idx];
}

Result<const ProjectedCapture*, CaptureProjectionError> CaptureProjection::at(
    std::size_t capture_index) const & {
    const ProjectedCapture* cap = find(capture_index);
    if (cap == nullptr) {
        return std::unexpected(CaptureProjectionError{
            CaptureProjectionErrorCode::capture_index_out_of_range,
            capture_index,
            true,
            0,
            false,
            {},
            false,
        });
    }
    return cap;
}

Result<const ProjectedCapture*, CaptureProjectionError> CaptureProjection::require_matched(
    std::size_t capture_index) const & {
    auto cap = at(capture_index);
    if (!cap) {
        return std::unexpected(cap.error());
    }
    if (!(*cap)->matched()) {
        return std::unexpected(make_unmatched_error(capture_index, (*cap)->range()));
    }
    return *cap;
}

Result<Bytes, CaptureProjectionError> CaptureProjection::capture_bytes(
    std::size_t capture_index) const & {
    auto cap = at(capture_index);
    if (!cap) {
        return std::unexpected(cap.error());
    }
    return (*cap)->require_bytes();
}

Result<std::string_view, CaptureProjectionError> CaptureProjection::capture_text(
    std::size_t capture_index) const & {
    auto cap = at(capture_index);
    if (!cap) {
        return std::unexpected(cap.error());
    }
    return (*cap)->require_text();
}

Result<Buffer, CaptureProjectionError> CaptureProjection::clone_capture_bytes(
    std::size_t capture_index) const {
    auto cap = at(capture_index);
    if (!cap) {
        return std::unexpected(cap.error());
    }
    return (*cap)->clone_bytes();
}

Result<std::string, CaptureProjectionError> CaptureProjection::copy_capture_text(
    std::size_t capture_index) const {
    auto cap = at(capture_index);
    if (!cap) {
        return std::unexpected(cap.error());
    }
    return (*cap)->require_copy_text();
}

Result<Bytes, CaptureProjectionError> CaptureProjection::slice_bytes(
    std::size_t capture_index, std::size_t offset, std::size_t length) const & {
    auto cap = at(capture_index);
    if (!cap) {
        return std::unexpected(cap.error());
    }
    return (*cap)->slice_bytes(offset, length);
}

Result<std::string_view, CaptureProjectionError> CaptureProjection::slice_text(
    std::size_t capture_index, std::size_t offset, std::size_t length) const & {
    auto cap = at(capture_index);
    if (!cap) {
        return std::unexpected(cap.error());
    }
    return (*cap)->slice_text(offset, length);
}

Result<std::optional<CaptureProjection>, CaptureSearchError>
search_captures(const Regex& regex, TextView input, std::size_t start) {
    auto found = regex.search(input, start);
    if (!found) return std::unexpected(CaptureSearchError{found.error()});
    if (!*found) return std::optional<CaptureProjection>{};
    const auto& match = **found;
    std::size_t total = 0;
    const auto limit = regex.options().max_output_bytes;
    const auto within_budget = [&](RegexCapture capture) {
        if (!capture.matched || capture.begin > capture.end || capture.end > input.byte_size()) return true;
        const auto count = capture.end - capture.begin;
        if (count > limit - total) return false;
        total += count;
        return true;
    };
    if (!within_budget(match.whole))
        return std::unexpected(CaptureSearchError{RegexError{RegexErrorCode::output_limit}});
    for (const auto& capture : match.groups)
        if (!within_budget(capture))
            return std::unexpected(CaptureSearchError{RegexError{RegexErrorCode::output_limit}});
    auto projected = CaptureProjection::extract(match, input.utf8());
    if (!projected) return std::unexpected(CaptureSearchError{projected.error()});
    return std::optional<CaptureProjection>(std::move(*projected));
}

} // namespace cx
