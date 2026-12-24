#pragma once

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace cx::gpui {

class TextEdit {
public:
    enum class Status { ok, invalid_utf8, forbidden_line_break, too_large, no_composition };

    struct Selection {
        std::size_t begin{};
        std::size_t end{};
        [[nodiscard]] bool empty() const noexcept { return begin == end; }
        [[nodiscard]] std::size_t size() const noexcept { return end - begin; }
    };

    explicit TextEdit(std::size_t max_bytes = 1U << 20) : max_bytes_(max_bytes) {}

    [[nodiscard]] const std::string& text() const noexcept { return text_; }
    [[nodiscard]] std::size_t max_bytes() const noexcept { return max_bytes_; }
    [[nodiscard]] std::size_t anchor() const noexcept { return anchor_; }
    [[nodiscard]] std::size_t caret() const noexcept { return caret_; }
    [[nodiscard]] Selection selection() const noexcept {
        return {std::min(anchor_, caret_), std::max(anchor_, caret_)};
    }
    [[nodiscard]] bool has_selection() const noexcept { return anchor_ != caret_; }
    [[nodiscard]] bool composing() const noexcept { return composition_.has_value(); }
    [[nodiscard]] std::string_view preedit() const noexcept {
        return composition_ ? std::string_view(*composition_) : std::string_view{};
    }

    Status set_text(std::string_view value) {
        const auto status = validate(value);
        if (status != Status::ok) return status;
        text_.assign(value);
        anchor_ = caret_ = text_.size();
        composition_.reset();
        return Status::ok;
    }

    Status set_selection(std::size_t anchor, std::size_t caret) noexcept {
        if (!boundary(text_, anchor) || !boundary(text_, caret)) return Status::invalid_utf8;
        anchor_ = anchor;
        caret_ = caret;
        return Status::ok;
    }

    Status replace_selection(std::string_view value) {
        const auto status = validate(value);
        if (status != Status::ok) return status;
        const auto range = selection();
        if (value.size() > max_bytes_ - (text_.size() - range.size())) return Status::too_large;
        text_.replace(range.begin, range.size(), value);
        anchor_ = caret_ = range.begin + value.size();
        composition_.reset();
        return Status::ok;
    }

    bool backspace() { if (has_selection()) return replace_selection({}) == Status::ok; if (caret_ == 0) return false; anchor_ = previous(text_, caret_); return replace_selection({}) == Status::ok; }
    bool erase_forward() { if (has_selection()) return replace_selection({}) == Status::ok; if (caret_ == text_.size()) return false; anchor_ = next(text_, caret_); return replace_selection({}) == Status::ok; }

    void move_left(bool extend = false) noexcept { move_to(has_selection() && !extend ? selection().begin : previous(text_, caret_), extend); }
    void move_right(bool extend = false) noexcept { move_to(has_selection() && !extend ? selection().end : next(text_, caret_), extend); }
    void home(bool extend = false) noexcept { move_to(0, extend); }
    void end(bool extend = false) noexcept { move_to(text_.size(), extend); }

    Status set_preedit(std::string_view value) {
        const auto status = validate(value);
        if (status != Status::ok) return status;
        composition_ = std::string(value);
        return Status::ok;
    }
    Status commit_preedit() {
        if (!composition_) return Status::no_composition;
        const auto value = *composition_;
        const auto status = replace_selection(value);
        if (status == Status::ok) composition_.reset();
        return status;
    }
    Status cancel_preedit() noexcept {
        if (!composition_) return Status::no_composition;
        composition_.reset();
        return Status::ok;
    }

private:
    static bool decode(std::string_view s, std::size_t i, std::size_t& width) noexcept {
        const auto b0 = static_cast<unsigned char>(s[i]);
        if (b0 <= 0x7f) { width = 1; return true; }
        if (b0 >= 0xc2 && b0 <= 0xdf) width = 2;
        else if (b0 >= 0xe0 && b0 <= 0xef) width = 3;
        else if (b0 >= 0xf0 && b0 <= 0xf4) width = 4;
        else return false;
        if (i + width > s.size()) return false;
        for (std::size_t j = 1; j < width; ++j) if ((static_cast<unsigned char>(s[i + j]) & 0xc0) != 0x80) return false;
        const auto b1 = static_cast<unsigned char>(s[i + 1]);
        if ((b0 == 0xe0 && b1 < 0xa0) || (b0 == 0xed && b1 >= 0xa0) ||
            (b0 == 0xf0 && b1 < 0x90) || (b0 == 0xf4 && b1 >= 0x90)) return false;
        return true;
    }
    static Status validate(std::string_view s) noexcept {
        for (std::size_t i = 0; i < s.size();) {
            std::size_t width{};
            if (!decode(s, i, width)) return Status::invalid_utf8;
            if (s[i] == '\r' || s[i] == '\n') return Status::forbidden_line_break;
            i += width;
        }
        return Status::ok;
    }
    static bool boundary(std::string_view s, std::size_t p) noexcept {
        return p <= s.size() && (p == s.size() || (static_cast<unsigned char>(s[p]) & 0xc0) != 0x80);
    }
    static std::size_t next(std::string_view s, std::size_t p) noexcept {
        if (p >= s.size()) return s.size();
        std::size_t width{};
        return decode(s, p, width) ? p + width : p + 1;
    }
    static std::size_t previous(std::string_view s, std::size_t p) noexcept {
        if (p == 0) return 0;
        --p;
        while (p > 0 && (static_cast<unsigned char>(s[p]) & 0xc0) == 0x80) --p;
        return p;
    }
    void move_to(std::size_t p, bool extend) noexcept { caret_ = p; if (!extend) anchor_ = p; }

    std::string text_;
    std::size_t max_bytes_;
    std::size_t anchor_{};
    std::size_t caret_{};
    std::optional<std::string> composition_;
};

} // namespace cx::gpui
