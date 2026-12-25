#pragma once

#include "ime.hpp"
#include "input.hpp"
#include "scene.hpp"
#include "text_buffer.hpp"
#include "text_layout.hpp"
#include "text_clipboard.hpp"
#include "widgets.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>

namespace cx::gpui {

// Single-line UTF-8 field. Offsets are byte offsets at code point boundaries.
// The fallback metrics use TextLayout cells, with configurable pixel advance.
class TextField final : public Widget {
public:
    enum class Result { unhandled, handled, changed, invalid_utf8, line_break, too_large, ime_error, clipboard_error };

    explicit TextField(ViewId id, WidgetStyle style = {}, std::size_t max_bytes = 1U << 20)
        : Widget(style), id_(id), buffer_(max_bytes) {}
    TextField(const TextField&) = delete;
    TextField& operator=(const TextField&) = delete;

    [[nodiscard]] ViewId id() const noexcept { return id_; }
    [[nodiscard]] const std::string& text() const noexcept { return buffer_.text(); }
    [[nodiscard]] std::size_t caret() const noexcept { return buffer_.caret(); }
    [[nodiscard]] std::size_t anchor() const noexcept { return buffer_.anchor(); }
    [[nodiscard]] TextBuffer::Selection selection() const noexcept { return buffer_.selection(); }
    [[nodiscard]] bool composing() const noexcept { return ime_.active(); }
    [[nodiscard]] const std::string& last_error() const noexcept { return error_; }
    void set_clipboard(TextClipboard clipboard) { clipboard_=std::move(clipboard); }

    // Zero restores the font-size-derived advance.
    void set_cell_width(float width) noexcept {
        cell_width_ = std::isfinite(width) && width > 0 ? width : 0;
    }
    void set_selection_color(Color color) noexcept { selection_color_ = color; }

    Result set_text(std::string_view value) {
        if (const auto r = check_line(value); r != Result::handled) return r;
        const auto status = buffer_.set_text(value);
        if (status != TextBuffer::Status::ok) return translate(status);
        invalidate_ime();
        error_.clear();
        return Result::changed;
    }

    Result set_selection(std::size_t anchor, std::size_t caret) noexcept {
        const auto status = buffer_.set_grapheme_selection(anchor, caret);
        if (status != TextBuffer::Status::ok) return translate(status);
        invalidate_ime();
        return Result::handled;
    }

    // Call when the host changes focus, including changes made through FocusManager.
    void set_focused(bool focused) noexcept {
        Widget::set_focused(focused);
        if (!focused_) { pressed_ = false; invalidate_ime(); }
    }
    void set_enabled(bool enabled) noexcept {
        Widget::set_enabled(enabled);
        if (!enabled_) invalidate_ime();
    }

    bool pointer_press(Point point) noexcept override {
        if (!Widget::pointer_press(point)) return false;
        if (!id_) { pressed_ = false; focused_ = false; return false; }
        invalidate_ime();
        const auto offset = hit_test(point.x);
        (void)buffer_.set_selection(offset, offset);
        return true;
    }

    // Shift-click and pointer dragging preserve the original anchor.
    Result place_caret(float x, bool extend = false) noexcept {
        if (!enabled_ || !focused_) return Result::unhandled;
        const auto offset = hit_test(x);
        return set_selection(extend ? buffer_.anchor() : offset, offset);
    }

    [[nodiscard]] std::size_t hit_test(float x) const noexcept {
        const float relative = x - (bounds_.x + style_.padding);
        if (!(relative > 0)) return 0;
        const auto& value = buffer_.text();
        const TextLayout layout(value);
        const float advance = cell_width();
        std::size_t previous = 0;
        float previous_x = 0;
        const GraphemeText graphemes(value);
        for (std::size_t i = 0; i < value.size();) {
            i=graphemes.at_boundary(i).end;
            const float next_x = static_cast<float>(layout.byte_to_position(i).column) * advance;
            if (relative <= (previous_x + next_x) * 0.5f) return previous;
            previous = i;
            previous_x = next_x;
        }
        return value.size();
    }

    Result handle(const InputEvent& event) {
        if (!enabled_) return Result::unhandled;
        if (const auto* p = std::get_if<PointerEvent>(&event)) {
            if (p->kind == PointerEvent::Kind::down && p->button == MouseButton::left)
                return pointer_press(p->position) ? Result::handled : Result::unhandled;
            if (p->kind == PointerEvent::Kind::up && p->button == MouseButton::left)
                return pointer_release(p->position) ? Result::handled : Result::unhandled;
            if (p->kind == PointerEvent::Kind::move && pressed_ && focused_)
                return place_caret(p->position.x, true);
            return Result::unhandled;
        }
        if (!focused_) return Result::unhandled;
        if (const auto* input = std::get_if<TextEvent>(&event)) return insert(input->utf8);
        if (const auto* input = std::get_if<CompositionEvent>(&event)) return handle_composition(*input);
        if (const auto* key = std::get_if<KeyEvent>(&event)) return handle_key(*key);
        return Result::unhandled;
    }

    Result insert(std::string_view value) {
        if (!enabled_ || !focused_) return Result::unhandled;
        if (const auto r = check_line(value); r != Result::handled) return r;
        const auto status = buffer_.replace_selection(value);
        if (status != TextBuffer::Status::ok) return translate(status);
        buffer_.align_grapheme_selection();
        invalidate_ime();
        error_.clear();
        return Result::changed;
    }

    Result copy() {
        if(!clipboard_.write) return Result::unhandled;
        const auto selected=selection();
        if(selected.empty()) return Result::handled;
        const std::string owned=buffer_.text().substr(selected.begin,selected.size());
        const auto result=clipboard_.write(owned);
        if(!result) { error_=result.error(); return Result::clipboard_error; }
        error_.clear(); return Result::handled;
    }
    Result cut() {
        const auto copied=copy();
        if(copied!=Result::handled) return copied;
        if(!buffer_.erase_selection()) return Result::handled;
        invalidate_ime(); buffer_.align_grapheme_selection(); return Result::changed;
    }
    Result paste() {
        if(!clipboard_.read) return Result::unhandled;
        const auto result=clipboard_.read(buffer_.max_bytes());
        if(!result) { error_=result.error(); return Result::clipboard_error; }
        if(result->size()>buffer_.max_bytes()) return Result::too_large;
        return insert(*result);
    }

    Result begin_composition() {
        if (!enabled_ || !focused_ || !id_) return Result::unhandled;
        return ime_.begin(buffer_, id_, revision_) == ImeController::Status::ok
            ? Result::handled : Result::ime_error;
    }
    Result update_composition(std::string_view value, std::size_t caret,
                              ImeController::Range range = {}) {
        if (!focused_ || !enabled_) return Result::unhandled;
        if (const auto r = check_line(value); r != Result::handled) return r;
        if(!ime_.active()) return Result::ime_error;
        const auto drawing=ime_.drawing();
        if(value.size()>buffer_.max_bytes()-(buffer_.text().size()-(drawing.replace_end-drawing.replace_begin)))
            return Result::too_large;
        const auto status = ime_.update(id_, revision_, value, caret, range);
        if (status == ImeController::Status::invalid_utf8) return Result::invalid_utf8;
        return status == ImeController::Status::ok ? Result::handled : Result::ime_error;
    }
    Result commit_composition() {
        if (!focused_ || !enabled_) return Result::unhandled;
        const auto status = ime_.commit(id_, revision_);
        if (status != ImeController::Status::ok) return Result::ime_error;
        buffer_.align_grapheme_selection();
        ++revision_;
        return Result::changed;
    }
    Result cancel_composition() noexcept {
        return ime_.cancel() == ImeController::Status::ok ? Result::handled : Result::unhandled;
    }

    Result handle_composition(const CompositionEvent& event) {
        if(!enabled_ || !focused_) return Result::unhandled;
        switch(event.kind) {
        case CompositionEvent::Kind::start: return begin_composition();
        case CompositionEvent::Kind::cancel: return cancel_composition();
        case CompositionEvent::Kind::update:
            return update_composition(event.text,event.caret,{event.selection_begin,event.selection_end});
        case CompositionEvent::Kind::commit: {
            if(event.continuation && !composing()) return Result::unhandled;
            const bool started=!composing();
            if(started) {
                const auto begin=begin_composition();
                if(begin!=Result::handled) return begin;
            }
            const auto update=update_composition(event.text,event.caret,{event.selection_begin,event.selection_end});
            if(update!=Result::handled) {
                if(started) (void)cancel_composition();
                return update;
            }
            return commit_composition();
        }
        }
        return Result::unhandled;
    }

    [[nodiscard]] Size measure(Size available) const {
        const TextLayout layout(buffer_.text());
        const auto columns=layout.byte_to_position(buffer_.text().size()).column;
        const float padding=std::max(0.0f,style_.padding);
        const float width=(static_cast<float>(std::max<std::size_t>(1,columns))*cell_width())+2*padding;
        const float height=std::max(1.0f,style_.font_size)+2*padding;
        const auto constrain=[](float desired,float limit) {
            return std::isfinite(limit)?std::min(desired,std::max(0.0f,limit)):desired;
        };
        return {constrain(width,available.width),constrain(height,available.height)};
    }
    void layout(Rect bounds) noexcept { set_bounds(bounds); }

    // Returns false if the scene cannot accept all commands. draw() implements Widget.
    [[nodiscard]] bool paint(Scene& scene) const {
        if (!scene.rect({bounds_, fill_color(), style_.corner_radius})) return false;
        if (!scene.push_clip(bounds_)) return false;
        const float x = bounds_.x + style_.padding;
        const float y = bounds_.y + style_.padding;
        std::string display = buffer_.text();
        auto range = buffer_.selection();
        std::size_t cursor = buffer_.caret();
        if (ime_.active()) {
            const auto d = ime_.drawing();
            display.replace(d.replace_begin, d.replace_end - d.replace_begin, d.text);
            range = {d.replace_begin + d.selection.begin, d.replace_begin + d.selection.end};
            cursor = d.replace_begin + d.caret;
        }
        const TextLayout layout(display);
        const auto pixel = [&](std::size_t offset) {
            return x + static_cast<float>(layout.byte_to_position(offset).column) * cell_width();
        };
        bool ok = true;
        if (focused_ && !range.empty()) {
            const float left = pixel(range.begin);
            ok = scene.rect({{left, y, pixel(range.end) - left, style_.font_size}, selection_color_, 0});
        }
        if (ok) ok = scene.text({{x, y}, display, text_color(), style_.font_size});
        if (ok && focused_ && enabled_) {
            ok = scene.rect({{pixel(cursor), y, 1.0f, style_.font_size}, style_.focus_color, 0});
        }
        const bool popped = scene.pop_clip();
        return ok && popped;
    }
    void draw(Scene& scene) const override { (void)paint(scene); }

private:
    static Result check_line(std::string_view value) noexcept {
        return value.find_first_of("\r\n") == std::string_view::npos
            ? Result::handled : Result::line_break;
    }
    static Result translate(TextBuffer::Status status) noexcept {
        switch (status) {
        case TextBuffer::Status::ok: return Result::handled;
        case TextBuffer::Status::invalid_utf8:
        case TextBuffer::Status::invalid_boundary: return Result::invalid_utf8;
        case TextBuffer::Status::too_large: return Result::too_large;
        }
        return Result::unhandled;
    }
    [[nodiscard]] float cell_width() const noexcept {
        return cell_width_ > 0 ? cell_width_ : std::max(1.0f, style_.font_size * 0.6f);
    }
    void invalidate_ime() noexcept {
        ++revision_;
        if (ime_.active()) (void)ime_.cancel();
    }
    Result handle_key(const KeyEvent& event) {
        if (!event.pressed) return Result::unhandled;
        const auto has = [&](Modifier m) {
            return (event.modifiers & static_cast<std::uint8_t>(m)) != 0;
        };
        const bool shift = has(Modifier::shift);
        const bool command = has(Modifier::control) || has(Modifier::super);
        if (has(Modifier::alt)) return Result::unhandled;
        if (command && event.key == Key::a) return set_selection(0, buffer_.text().size());
        if (command && event.key == Key::c) return copy();
        if (command && event.key == Key::x) return cut();
        if (command && event.key == Key::v) return paste();
        if (command && (event.key == Key::z || (event.key == Key::y && !shift))) {
            invalidate_ime();
            const bool changed = (shift || event.key == Key::y) ? buffer_.redo() : buffer_.undo();
            if(changed) buffer_.align_grapheme_selection();
            return changed ? Result::changed : Result::handled;
        }
        if (command) {
            switch (event.key) {
            case Key::left: return move_word(false, shift);
            case Key::right: return move_word(true, shift);
            case Key::backspace: return erase_word(false);
            case Key::delete_key: return erase_word(true);
            default: return Result::unhandled;
            }
        }
        if (event.key == Key::escape && ime_.active()) return cancel_composition();
        switch (event.key) {
        case Key::left: invalidate_ime(); move_horizontal(false, shift); break;
        case Key::right: invalidate_ime(); move_horizontal(true, shift); break;
        case Key::home: invalidate_ime(); (void)buffer_.set_selection(shift ? buffer_.anchor() : 0, 0); break;
        case Key::end: {
            invalidate_ime();
            const auto end = buffer_.text().size();
            (void)buffer_.set_selection(shift ? buffer_.anchor() : end, end);
            break;
        }
        case Key::backspace:
            invalidate_ime();
            return buffer_.backspace() ? Result::changed : Result::handled;
        case Key::delete_key:
            invalidate_ime();
            return buffer_.erase_forward() ? Result::changed : Result::handled;
        default: return Result::unhandled;
        }
        return Result::handled;
    }
    Result move_word(bool right, bool extend) noexcept {
        const auto range = buffer_.selection();
        const auto cursor = !extend && !range.empty()
            ? (right ? range.end : range.begin) : buffer_.word_boundary(buffer_.caret(), right);
        return set_selection(extend ? buffer_.anchor() : cursor, cursor);
    }
    Result erase_word(bool right) {
        invalidate_ime();
        const auto range = buffer_.selection();
        const auto cursor = buffer_.caret();
        const auto boundary = range.empty() ? buffer_.word_boundary(cursor, right) : cursor;
        const auto begin = range.empty() ? std::min(cursor, boundary) : range.begin;
        const auto end = range.empty() ? std::max(cursor, boundary) : range.end;
        if (begin == end) return Result::handled;
        const auto status = buffer_.replace_range(begin, end, {}, begin, begin);
        if (status != TextBuffer::Status::ok) return translate(status);
        buffer_.align_grapheme_selection();
        return Result::changed;
    }
    void move_horizontal(bool right, bool extend) noexcept {
        const auto range = buffer_.selection();
        const auto anchor = buffer_.anchor();
        auto cursor = buffer_.caret();
        const auto& value = buffer_.text();
        if (!extend && !range.empty()) cursor = right ? range.end : range.begin;
        else if (right) cursor=buffer_.next_grapheme(cursor);
        else cursor=buffer_.previous_grapheme(cursor);
        (void)buffer_.set_grapheme_selection(extend ? anchor : cursor, cursor);
    }

    ViewId id_{};
    TextBuffer buffer_;
    ImeController ime_;
    TextClipboard clipboard_;
    std::string error_;
    std::uint64_t revision_{};
    float cell_width_{};
    Color selection_color_{65, 105, 180, 180};
};

} // namespace cx::gpui
