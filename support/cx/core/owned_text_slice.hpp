#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "owned_text.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace cx {

// An owning UTF-8 byte slice. Copies and sub-slices share immutable string
// storage, so the view remains valid after the source object is moved or
// destroyed. Construction and slicing use TextView's UTF-8 checks.
class OwnedTextSlice {
    std::shared_ptr<const std::string> owner_;
    std::size_t offset_ = 0;
    std::size_t size_ = 0;

    OwnedTextSlice(std::shared_ptr<const std::string> owner, std::size_t offset,
                   std::size_t size) noexcept
        : owner_(std::move(owner)), offset_(offset), size_(size) {}

  public:
    OwnedTextSlice() noexcept = default;
    OwnedTextSlice(const OwnedTextSlice &) noexcept = default;
    OwnedTextSlice &operator=(const OwnedTextSlice &) noexcept = default;
    OwnedTextSlice(OwnedTextSlice &&other) noexcept
        : owner_(std::move(other.owner_)), offset_(std::exchange(other.offset_, 0)),
          size_(std::exchange(other.size_, 0)) {}
    OwnedTextSlice &operator=(OwnedTextSlice &&other) noexcept {
        if (this != &other) {
            owner_ = std::move(other.owner_);
            offset_ = std::exchange(other.offset_, 0);
            size_ = std::exchange(other.size_, 0);
        }
        return *this;
    }
    ~OwnedTextSlice() = default;

    // Validate and copy UTF-8 bytes into shared immutable storage.
    [[nodiscard]] static Result<OwnedTextSlice, TextError>
    from_utf8(std::string_view input) {
        auto checked = TextView::check(input);
        if (!checked)
            return std::unexpected(checked.error());
        auto owner = std::make_shared<const std::string>(input);
        return OwnedTextSlice(std::move(owner), 0, input.size());
    }

    // A bounded character array retains its known length and interior NULs,
    // omitting only a final terminator just as Text::from_utf8 does.
    template <std::size_t N>
        requires(N > 0)
    [[nodiscard]] static Result<OwnedTextSlice, TextError>
    from_utf8(const char (&input)[N]) {
        const std::size_t size = input[N - 1] == '\0' ? N - 1 : N;
        return from_utf8(std::string_view(input, size));
    }

    static void from_utf8(std::nullptr_t) = delete;

    // Take ownership of a Text value, preserving its validated UTF-8 bytes.
    [[nodiscard]] static OwnedTextSlice from_text(Text text) {
        auto owner = std::make_shared<const std::string>(text.utf8());
        const std::size_t size = owner->size();
        return OwnedTextSlice(std::move(owner), 0, size);
    }

    [[nodiscard]] std::string_view utf8() const & noexcept {
        if (!owner_)
            return {};
        return std::string_view(*owner_).substr(offset_, size_);
    }

    void utf8() && = delete;
    void utf8() const && = delete;

    [[nodiscard]] Result<TextView, TextError> view() const & noexcept {
        return TextView::check(utf8());
    }
    void view() && = delete;
    void view() const && = delete;

    [[nodiscard]] std::size_t byte_size() const noexcept { return size_; }
    [[nodiscard]] bool empty() const noexcept { return size_ == 0; }

    [[nodiscard]] std::size_t code_points() const noexcept {
        std::size_t count = 0;
        const auto bytes = utf8();
        for (char byte : bytes) {
            if (!detail::is_utf8_continuation_char(byte))
                ++count;
        }
        return count;
    }

    template <class Offset, class Count>
    [[nodiscard]] Result<OwnedTextSlice, TextError>
    slice_bytes(Offset offset, Count count) const noexcept {
        auto checked = view();
        if (!checked)
            return std::unexpected(checked.error());
        auto subview = checked->slice_bytes(offset, count);
        if (!subview)
            return std::unexpected(subview.error());
        // TextView already validated the requested byte offset. Use that
        // integer, not a pointer difference (default empty views may be null).
        const std::size_t relative = static_cast<std::size_t>(detail::unwrap_index(offset));
        return OwnedTextSlice(owner_, offset_ + relative, subview->byte_size());
    }

    // Split at a checked UTF-8 byte boundary. The split offset is interpreted
    // relative to this slice; both returned values retain the shared owner.
    template <class Offset>
    [[nodiscard]] Result<std::pair<OwnedTextSlice, OwnedTextSlice>, TextError>
    split_at(Offset offset) const noexcept {
        auto checked = view();
        if (!checked)
            return std::unexpected(checked.error());
        const auto raw = detail::unwrap_index(offset);
        if (std::cmp_less(raw, 0) || std::cmp_greater(raw, checked->byte_size()))
            return std::unexpected(TextError::out_of_range(
                std::cmp_less(raw, 0) ? 0 : checked->byte_size(),
                TextOperation::text_slice_bytes));
        const std::size_t point = static_cast<std::size_t>(raw);
        auto first = slice_bytes(0, point);
        if (!first)
            return std::unexpected(first.error());
        auto second = slice_bytes(point, checked->byte_size() - point);
        if (!second)
            return std::unexpected(second.error());
        return std::pair<OwnedTextSlice, OwnedTextSlice>{std::move(*first), std::move(*second)};
    }

    bool operator==(const OwnedTextSlice &other) const noexcept { return utf8() == other.utf8(); }
};

} // namespace cx
