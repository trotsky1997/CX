#pragma once

#include "../core/unicode.hpp"

#include <algorithm>
#include <string>
#include <string_view>

namespace cx::gpui {

// XIM replacement/caret positions count characters. Native Window translates
// them through Core to the UTF-8 byte offsets consumed by normal UI inputs.
class X11PreeditBuffer {
public:
    static constexpr std::size_t max_bytes=65536;
    [[nodiscard]] const std::string& text() const noexcept { return text_; }
    [[nodiscard]] std::size_t caret() const noexcept { return caret_; }
    void clear() noexcept { text_.clear(); caret_=0; }
    bool replace(std::size_t first,std::size_t count,std::string_view replacement,std::size_t caret) {
        const auto source=cx::TextView::check(text_);
        const auto incoming=cx::TextView::check(replacement);
        if(!source || !incoming || first>source->code_points() || count>source->code_points()-first) return false;
        const auto begin=cx::codepoint_to_byte_offset(*source,first);
        const auto end=cx::codepoint_to_byte_offset(*source,first+count);
        if(!begin || !end || replacement.size()>max_bytes-(text_.size()-(*end-*begin))) return false;
        auto candidate=text_; candidate.replace(*begin,*end-*begin,replacement);
        const auto text=cx::TextView::check(candidate);
        if(!text) return false;
        const auto offset=cx::codepoint_to_byte_offset(*text,std::min(caret,text->code_points()));
        if(!offset) return false;
        text_=std::move(candidate); caret_=*offset; return true;
    }
    bool move_caret(std::size_t character) {
        const auto text=cx::TextView::check(text_);
        if(!text) return false;
        const auto offset=cx::codepoint_to_byte_offset(*text,std::min(character,text->code_points()));
        if(!offset) return false;
        caret_=*offset; return true;
    }
private:
    std::string text_;
    std::size_t caret_{};
};

// XLookupString's no-XIM fallback returns Latin-1, not UTF-8. Key commands
// deliver controls; only printable text is sent through the text input route.
[[nodiscard]] inline std::string x11_latin1_text(std::string_view bytes) {
    std::u32string scalars;
    for(const auto byte:bytes) {
        const auto value=static_cast<unsigned char>(byte);
        if(value>=32 && value!=127 && !(value>=128 && value<160))
            scalars.push_back(static_cast<char32_t>(value));
    }
    const auto text=cx::text_from_utf32(scalars);
    return text?std::string(text->utf8()):std::string{};
}

} // namespace cx::gpui
