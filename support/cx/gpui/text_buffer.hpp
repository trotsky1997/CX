#pragma once

#include "grapheme_text.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::gpui {

// Owning UTF-8 multiline text model. Offsets and columns are byte-oriented;
// line breaks are stored as LF. No clipboard or platform integration is used.
class TextBuffer {
public:
    enum class Status { ok, invalid_utf8, invalid_boundary, too_large };
    enum class NewlineMode { preserve_lf, normalize_crlf };

    struct Selection {
        std::size_t begin{}, end{};
        [[nodiscard]] bool empty() const noexcept { return begin == end; }
        [[nodiscard]] std::size_t size() const noexcept { return end - begin; }
    };
    struct LinePosition { std::size_t line{}, column{}; };

    explicit TextBuffer(std::size_t max_bytes = 1U << 20,
                        std::size_t undo_entries = 128,
                        std::size_t undo_bytes = 8U << 20)
        : max_bytes_(max_bytes), undo_entries_(undo_entries), undo_bytes_(undo_bytes) {}

    [[nodiscard]] const std::string& text() const noexcept { return text_; }
    [[nodiscard]] std::size_t max_bytes() const noexcept { return max_bytes_; }
    [[nodiscard]] std::size_t anchor() const noexcept { return anchor_; }
    [[nodiscard]] std::size_t caret() const noexcept { return caret_; }
    [[nodiscard]] Selection selection() const noexcept { return {std::min(anchor_, caret_), std::max(anchor_, caret_)}; }
    [[nodiscard]] bool has_selection() const noexcept { return anchor_ != caret_; }
    [[nodiscard]] bool can_undo() const noexcept { return !undo_.empty(); }
    [[nodiscard]] bool can_redo() const noexcept { return !redo_.empty(); }

    // normalize_crlf converts CRLF pairs to LF. Lone CR bytes are invalid.
    Status set_text(std::string_view value, NewlineMode mode = NewlineMode::preserve_lf) {
        std::string normalized;
        if (mode == NewlineMode::normalize_crlf) {
            normalized.reserve(value.size());
            for (std::size_t i = 0; i < value.size(); ++i) {
                if (value[i] == '\r') {
                    if (i + 1 == value.size() || value[i + 1] != '\n') return Status::invalid_utf8;
                    normalized.push_back('\n'); ++i;
                } else normalized.push_back(value[i]);
            }
            value = normalized;
        }
        if (!valid_utf8(value)) return Status::invalid_utf8;
        if (value.size() > max_bytes_) return Status::too_large;
        text_.assign(value); anchor_ = caret_ = text_.size(); clear_history();
        return Status::ok;
    }

    Status set_selection(std::size_t anchor, std::size_t caret) noexcept {
        if (!boundary(text_, anchor) || !boundary(text_, caret)) return Status::invalid_boundary;
        anchor_ = anchor; caret_ = caret; return Status::ok;
    }
    // Interactive selections use grapheme boundaries; byte-oriented consumers
    // and IME replacement protocols retain the existing set_selection API.
    Status set_grapheme_selection(std::size_t anchor,std::size_t caret) noexcept {
        const GraphemeText graphemes(text_);
        if(!graphemes.boundary(anchor) || !graphemes.boundary(caret)) return Status::invalid_boundary;
        anchor_=anchor; caret_=caret; return Status::ok;
    }
    [[nodiscard]] std::size_t previous_grapheme(std::size_t offset) const noexcept {
        return GraphemeText(text_).previous(offset);
    }
    [[nodiscard]] std::size_t next_grapheme(std::size_t offset) const noexcept {
        return GraphemeText(text_).next(offset);
    }
    // Inserted marks can join adjacent text. Interactive adapters call this
    // after an edit/IME commit so no caret remains inside the resulting cluster.
    void align_grapheme_selection() noexcept {
        const GraphemeText graphemes(text_);
        if(!has_selection()) anchor_=caret_=graphemes.ceil(caret_);
        else if(anchor_<caret_) { anchor_=graphemes.floor(anchor_); caret_=graphemes.ceil(caret_); }
        else { anchor_=graphemes.ceil(anchor_); caret_=graphemes.floor(caret_); }
    }

    Status insert(std::string_view value) { return replace_selection(value); }
    // One transaction with the caller's actual pre-edit selection in history.
    Status replace_range(std::size_t begin,std::size_t end,std::string_view value,
                         std::size_t next_anchor,std::size_t next_caret) {
        if(begin>end || end>text_.size() || (begin<text_.size() && continuation(text_[begin])) ||
           (end<text_.size() && continuation(text_[end]))) return Status::invalid_boundary;
        if(!valid_utf8(value)) return Status::invalid_utf8;
        if(value.size()>max_bytes_-(text_.size()-(end-begin))) return Status::too_large;
        auto candidate=text_;
        candidate.replace(begin,end-begin,value);
        if(next_anchor>candidate.size() || next_caret>candidate.size() ||
           (next_anchor<candidate.size() && continuation(candidate[next_anchor])) ||
           (next_caret<candidate.size() && continuation(candidate[next_caret]))) return Status::invalid_boundary;
        auto before=state();
        text_=std::move(candidate); anchor_=next_anchor; caret_=next_caret;
        record(std::move(before)); return Status::ok;
    }
    Status replace_selection(std::string_view value) {
        if (!valid_utf8(value)) return Status::invalid_utf8;
        const auto r = selection();
        if (value.size() > max_bytes_ - (text_.size() - r.size())) return Status::too_large;
        State before = state();
        text_.replace(r.begin, r.size(), value);
        anchor_ = caret_ = r.begin + value.size();
        record(std::move(before));
        return Status::ok;
    }
    bool erase_selection() { return has_selection() && replace_selection({}) == Status::ok; }
    bool backspace() {
        if (has_selection()) {
            align_grapheme_selection(); const auto erased=erase_selection();
            if(erased) align_grapheme_selection(); return erased;
        }
        if (!caret_) return false;
        const GraphemeText graphemes(text_);
        const auto begin=graphemes.previous(caret_);
        caret_=graphemes.ceil(caret_); anchor_=begin;
        const bool erased=replace_selection({})==Status::ok;
        if(erased) align_grapheme_selection(); return erased;
    }
    bool erase_forward() {
        if (has_selection()) {
            align_grapheme_selection(); const auto erased=erase_selection();
            if(erased) align_grapheme_selection(); return erased;
        }
        if (caret_ == text_.size()) return false;
        const GraphemeText graphemes(text_);
        const auto end=graphemes.next(caret_);
        caret_=graphemes.floor(caret_); anchor_=end;
        const bool erased=replace_selection({})==Status::ok;
        if(erased) align_grapheme_selection(); return erased;
    }

    // Navigation uses grapheme boundaries with ASCII word/punctuation classes.
    // Non-ASCII graphemes join a word run and whitespace separates runs.
    std::size_t word_boundary(std::size_t offset,bool right) const noexcept {
        const GraphemeText graphemes(text());
        offset=graphemes.floor(std::min(offset,text().size()));
        if(right) {
            if(offset==text().size()) return offset;
            const auto first=word_class(static_cast<unsigned char>(text()[offset]));
            if(first!=WordClass::whitespace) {
                while(offset<text().size() && word_class(static_cast<unsigned char>(text()[offset]))==first)
                    offset=graphemes.at_boundary(offset).end;
            }
            while(offset<text().size() && word_class(static_cast<unsigned char>(text()[offset]))==WordClass::whitespace)
                offset=graphemes.at_boundary(offset).end;
            return offset;
        }
        std::size_t previous_start=0,run_start=0;
        WordClass previous=WordClass::whitespace;
        for(std::size_t at=0;at<offset;) {
            const auto kind=word_class(static_cast<unsigned char>(text()[at]));
            if(at==0 || kind!=previous) run_start=at;
            if(kind!=WordClass::whitespace) previous_start=run_start;
            previous=kind;
            at=graphemes.at_boundary(at).end;
        }
        return previous_start;
    }

    [[nodiscard]] LinePosition byte_to_line_position(std::size_t offset) const noexcept {
        offset = std::min(offset, text_.size());
        while (offset && offset < text_.size() && continuation(text_[offset])) --offset;
        std::size_t line = 0, start = 0;
        for (std::size_t i = 0; i < offset; ++i) if (text_[i] == '\n') { ++line; start = i + 1; }
        return {line, offset - start};
    }
    [[nodiscard]] std::size_t line_count() const noexcept {
        return 1 + static_cast<std::size_t>(std::count(text_.begin(), text_.end(), '\n'));
    }
    [[nodiscard]] std::size_t line_start(std::size_t line) const noexcept {
        if (!line) return 0;
        for (std::size_t i = 0, n = 0; i < text_.size(); ++i) if (text_[i] == '\n' && ++n == line) return i + 1;
        return text_.size();
    }

    bool undo() { return restore(undo_, redo_); }
    bool redo() { return restore(redo_, undo_); }
    void clear_history() noexcept { undo_.clear(); redo_.clear(); history_bytes_ = 0; }

private:
    enum class WordClass { whitespace, word, punctuation };
    static WordClass word_class(unsigned char byte) noexcept {
        if(byte==' ' || byte=='\t' || byte=='\n' || byte=='\r' || byte=='\f' || byte=='\v')
            return WordClass::whitespace;
        if(byte>=0x80 || (byte>='a' && byte<='z') || (byte>='A' && byte<='Z') ||
           (byte>='0' && byte<='9') || byte=='_') return WordClass::word;
        return WordClass::punctuation;
    }
    struct State { std::string text; std::size_t anchor{}, caret{}; };
    static bool continuation(char c) noexcept { return (static_cast<unsigned char>(c) & 0xc0) == 0x80; }
    static bool decode(std::string_view s, std::size_t i, std::size_t& w) noexcept {
        const auto b = static_cast<unsigned char>(s[i]);
        if (b < 0x80) { w = 1; return true; }
        if (b >= 0xc2 && b <= 0xdf) w = 2;
        else if (b >= 0xe0 && b <= 0xef) w = 3;
        else if (b >= 0xf0 && b <= 0xf4) w = 4;
        else return false;
        if (i + w > s.size()) return false;
        for (std::size_t j = 1; j < w; ++j) if (!continuation(s[i + j])) return false;
        const auto b1 = static_cast<unsigned char>(s[i + 1]);
        return !((b == 0xe0 && b1 < 0xa0) || (b == 0xed && b1 >= 0xa0) ||
                 (b == 0xf0 && b1 < 0x90) || (b == 0xf4 && b1 >= 0x90));
    }
    static bool valid_utf8(std::string_view s) noexcept {
        for (std::size_t i = 0, w = 0; i < s.size(); i += w) {
            if (!decode(s, i, w) || s[i] == '\r') return false;
        }
        return true;
    }
    static bool boundary(std::string_view s, std::size_t p) noexcept { return p <= s.size() && (p == s.size() || !continuation(s[p])); }
    static std::size_t next(std::string_view s, std::size_t p) noexcept {
        std::size_t w{}; return p < s.size() && decode(s, p, w) ? p + w : std::min(p + 1, s.size());
    }
    static std::size_t previous(std::string_view s, std::size_t p) noexcept {
        if (!p) return 0; --p; while (p && continuation(s[p])) --p; return p;
    }
    State state() const { return {text_, anchor_, caret_}; }
    static std::size_t cost(const State& a, const State& b) noexcept { return a.text.size() + b.text.size(); }
    void record(State before) {
        redo_.clear();
        State after = state();
        const auto n = cost(before, after);
        if (!undo_entries_ || n > undo_bytes_) { clear_history(); return; }
        while (!undo_.empty() && (undo_.size() >= undo_entries_ || history_bytes_ > undo_bytes_ - n)) {
            history_bytes_ -= cost(undo_.front().first, undo_.front().second); undo_.erase(undo_.begin());
        }
        history_bytes_ += n; undo_.emplace_back(std::move(before), std::move(after));
    }
    bool restore(std::vector<std::pair<State, State>>& from, std::vector<std::pair<State, State>>& to) {
        if (from.empty()) return false;
        auto item = std::move(from.back()); from.pop_back();
        history_bytes_ -= cost(item.first, item.second);
        const State target = (&from == &undo_) ? item.first : item.second;
        text_ = target.text; anchor_ = target.anchor; caret_ = target.caret;
        const auto n = cost(item.first, item.second);
        if (n <= undo_bytes_) {
            while (!to.empty() && (to.size() >= undo_entries_ || history_bytes_ > undo_bytes_ - n)) {
                history_bytes_ -= cost(to.front().first, to.front().second); to.erase(to.begin());
            }
            if (undo_entries_) { to.push_back(std::move(item)); history_bytes_ += n; }
        }
        return true;
    }

    std::string text_;
    std::size_t max_bytes_, undo_entries_, undo_bytes_, history_bytes_{};
    std::size_t anchor_{}, caret_{};
    std::vector<std::pair<State, State>> undo_, redo_;
};

} // namespace cx::gpui
