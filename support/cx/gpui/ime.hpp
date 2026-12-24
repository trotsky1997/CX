#pragma once

#include "input.hpp"
#include "text_buffer.hpp"
#include "text_edit.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>

namespace cx::gpui {

// Portable composition state for a text model. The model remains caller-owned;
// this controller owns its preedit string and snapshots the replacement range.
// Native adapters can translate their events into begin/update/commit/cancel.
class ImeController {
public:
    enum class Status { ok, invalid_utf8, invalid_boundary, no_composition, stale_target, model_error };

    struct Range {
        std::size_t begin{}, end{}; // UTF-8 byte offsets in preedit
        [[nodiscard]] std::size_t size() const noexcept { return end - begin; }
    };

    struct Drawing {
        ViewId target{};
        std::string_view text;
        Range selection{};
        std::size_t caret{};
        std::size_t replace_begin{}, replace_end{}; // offsets in committed model text
    };

    ImeController() = default;
    ImeController(const ImeController&) = delete;
    ImeController& operator=(const ImeController&) = delete;

    Status begin(TextEdit& model, ViewId target, std::uint64_t revision) {
        return begin_impl(model, target, revision);
    }
    Status begin(TextBuffer& model, ViewId target, std::uint64_t revision) {
        return begin_impl(model, target, revision);
    }

    // Every event supplies current focus and model revision. A focus transition,
    // model replacement, or revision mismatch invalidates the saved range.
    Status update(ViewId focused, std::uint64_t revision, std::string_view text,
                  std::size_t caret, Range selection = {0,0}) {
        if (!active_) return Status::no_composition;
        if (!current(focused, revision)) { cancel(); return Status::stale_target; }
        if (!valid_utf8(text)) return Status::invalid_utf8;
        if (!boundary(text, caret) || !boundary(text, selection.begin) ||
            !boundary(text, selection.end) || selection.begin > selection.end || selection.end > text.size())
            return Status::invalid_boundary;
        preedit_.assign(text);
        caret_ = caret;
        selection_ = selection;
        return Status::ok;
    }

    Status commit(ViewId focused, std::uint64_t revision) {
        if (!active_) return Status::no_composition;
        if (!current(focused, revision)) { cancel(); return Status::stale_target; }
        Status result = Status::model_error;
        if (auto p = std::get_if<TextEdit*>(&model_)) {
            if ((*p)->set_selection(replace_begin_, replace_end_) == TextEdit::Status::ok &&
                (*p)->replace_selection(preedit_) == TextEdit::Status::ok) result = Status::ok;
        } else if (auto p = std::get_if<TextBuffer*>(&model_)) {
            if ((*p)->set_selection(replace_begin_, replace_end_) == TextBuffer::Status::ok &&
                (*p)->replace_selection(preedit_) == TextBuffer::Status::ok) result = Status::ok;
        }
        clear();
        return result;
    }

    Status cancel() noexcept {
        if (!active_) return Status::no_composition;
        clear();
        return Status::ok;
    }

    // Call when focus changes or the bound target is removed/replaced.
    void focus_changed(ViewId focused) noexcept {
        if (active_ && focused != target_) clear();
    }
    void target_changed(ViewId target, std::uint64_t revision) noexcept {
        if (active_ && (target != target_ || revision != revision_)) clear();
    }

    [[nodiscard]] bool active() const noexcept { return active_; }
    [[nodiscard]] std::string_view preedit() const noexcept { return preedit_; }
    [[nodiscard]] Drawing drawing() const noexcept {
        return {target_, preedit_, selection_, caret_, replace_begin_, replace_end_};
    }

private:
    using Model = std::variant<std::monostate, TextEdit*, TextBuffer*>;

    template<class T>
    Status begin_impl(T& model, ViewId target, std::uint64_t revision) {
        if (!target) return Status::stale_target;
        model_ = &model;
        target_ = target;
        revision_ = revision;
        const auto range = model.selection();
        replace_begin_ = range.begin;
        replace_end_ = range.end;
        preedit_.clear();
        selection_ = {};
        caret_ = 0;
        active_ = true;
        return Status::ok;
    }

    [[nodiscard]] bool current(ViewId focused, std::uint64_t revision) const noexcept {
        return focused == target_ && revision == revision_ && !std::holds_alternative<std::monostate>(model_);
    }
    void clear() noexcept {
        model_ = std::monostate{};
        target_ = 0;
        revision_ = 0;
        replace_begin_ = replace_end_ = caret_ = 0;
        selection_ = {};
        preedit_.clear();
        active_ = false;
    }
    static bool boundary(std::string_view s, std::size_t p) noexcept {
        return p <= s.size() && (p == s.size() || (static_cast<unsigned char>(s[p]) & 0xc0) != 0x80);
    }
    static bool valid_utf8(std::string_view s) noexcept {
        for (std::size_t i = 0; i < s.size();) {
            const auto b = static_cast<unsigned char>(s[i]);
            std::size_t n = b <= 0x7f ? 1 : (b >= 0xc2 && b <= 0xdf ? 2 :
                             (b >= 0xe0 && b <= 0xef ? 3 : (b >= 0xf0 && b <= 0xf4 ? 4 : 0)));
            if (!n || i + n > s.size()) return false;
            for (std::size_t j = 1; j < n; ++j)
                if ((static_cast<unsigned char>(s[i + j]) & 0xc0) != 0x80) return false;
            if (n > 1) {
                const auto b1 = static_cast<unsigned char>(s[i + 1]);
                if ((b == 0xe0 && b1 < 0xa0) || (b == 0xed && b1 >= 0xa0) ||
                    (b == 0xf0 && b1 < 0x90) || (b == 0xf4 && b1 >= 0x90)) return false;
            }
            i += n;
        }
        return true;
    }

    Model model_{};
    ViewId target_{};
    std::uint64_t revision_{};
    std::size_t replace_begin_{}, replace_end_{};
    std::string preedit_;
    Range selection_{};
    std::size_t caret_{};
    bool active_{};
};

} // namespace cx::gpui
