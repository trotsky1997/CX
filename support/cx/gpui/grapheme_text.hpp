#pragma once

#include "../core/grapheme.hpp"

#include <algorithm>
#include <optional>

namespace cx::gpui {

// Borrowed adapter over Core's explicitly supported grapheme subset. A checked
// TextView is retained for this operation only; no text storage is owned here.
class GraphemeText {
public:
    struct Segment { std::size_t begin{},end{},cells{}; };
    explicit GraphemeText(std::string_view bytes) noexcept:bytes_(bytes) {
        const auto text=cx::TextView::check(bytes);
        if(text) text_=*text;
    }
    [[nodiscard]] bool valid() const noexcept { return text_.has_value(); }
    // offset is a known cluster boundary obtained from this adapter.
    [[nodiscard]] Segment at_boundary(std::size_t offset) const noexcept {
        offset=std::min(offset,bytes_.size());
        if(offset==bytes_.size()) return {offset,offset,0};
        if(text_) {
            const auto suffix=text_->slice_bytes(offset,bytes_.size()-offset);
            if(suffix) {
                const auto cluster=cx::grapheme_at(*suffix,0);
                if(cluster) return {offset,offset+cluster->byte_end,cluster->width};
            }
        }
        // TextLayout also accepts malformed external bytes. Preserve its
        // scalar/replacement-cell fallback; editors keep validated UTF-8.
        const auto first=static_cast<unsigned char>(bytes_[offset]);
        const auto width=first<0x80?1U:first>=0xc2 && first<=0xdf?2U:
                         first>=0xe0 && first<=0xef?3U:first>=0xf0 && first<=0xf4?4U:1U;
        if(width<=bytes_.size()-offset) {
            const auto scalar=cx::TextView::check(bytes_.substr(offset,width));
            if(scalar) return {offset,offset+width,1};
        }
        return {offset,offset+1,1};
    }
    [[nodiscard]] std::size_t floor(std::size_t offset) const noexcept {
        offset=std::min(offset,bytes_.size());
        std::size_t begin=0;
        while(begin<offset) {
            const auto end=at_boundary(begin).end;
            if(end>offset) return begin;
            begin=end;
        }
        return begin;
    }
    [[nodiscard]] std::size_t ceil(std::size_t offset) const noexcept {
        offset=std::min(offset,bytes_.size());
        const auto begin=floor(offset);
        return begin==offset?offset:at_boundary(begin).end;
    }
    [[nodiscard]] bool boundary(std::size_t offset) const noexcept {
        return offset<=bytes_.size() && floor(offset)==offset;
    }
    [[nodiscard]] std::size_t next(std::size_t offset) const noexcept {
        return at_boundary(floor(offset)).end;
    }
    [[nodiscard]] std::size_t previous(std::size_t offset) const noexcept {
        offset=std::min(offset,bytes_.size());
        std::size_t begin=0,previous=0;
        while(begin<offset) {
            previous=begin;
            const auto end=at_boundary(begin).end;
            if(end>=offset) return previous;
            begin=end;
        }
        return previous;
    }
private:
    std::string_view bytes_;
    std::optional<cx::TextView> text_;
};

} // namespace cx::gpui
