#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

namespace cx::gpui {

// Half-open item interval [first, last). Row heights and offsets are in
// logical pixels. Indices are clamped to the configured item count.
struct VirtualListRange {
    std::size_t first{};
    std::size_t last{};
};

// Fixed-height list model. Item count is bounded so the total content extent
// remains representable by the float geometry used by GPUI. Invalid dimensions
// become zero; valid dimensions are capped at max_dimension.
class VirtualListModel {
public:
    static constexpr float max_dimension = 1.0e30F;

    VirtualListModel(std::size_t item_count = 0, float row_height = 0.0F,
                     float viewport_height = 0.0F, std::size_t overscan = 0) noexcept {
        set_row_height(row_height);
        set_viewport_height(viewport_height);
        set_overscan(overscan);
        set_item_count(item_count);
    }

    void set_item_count(std::size_t count) noexcept {
        item_count_ = std::min(count, max_item_count());
        clamp_offset();
    }

    void set_row_height(float height) noexcept {
        row_height_ = dimension(height);
        item_count_ = std::min(item_count_, max_item_count());
        clamp_offset();
    }

    void set_viewport_height(float height) noexcept {
        viewport_height_ = dimension(height);
        clamp_offset();
    }

    void set_overscan(std::size_t rows) noexcept { overscan_ = rows; }

    [[nodiscard]] std::size_t item_count() const noexcept { return item_count_; }
    [[nodiscard]] float row_height() const noexcept { return row_height_; }
    [[nodiscard]] float viewport_height() const noexcept { return viewport_height_; }
    [[nodiscard]] std::size_t overscan() const noexcept { return overscan_; }
    [[nodiscard]] float content_height() const noexcept {
        return row_height_ * static_cast<float>(item_count_);
    }
    [[nodiscard]] float max_scroll_offset() const noexcept {
        return std::max(0.0F, content_height() - viewport_height_);
    }
    [[nodiscard]] float scroll_offset() const noexcept { return scroll_offset_; }

    void set_scroll_offset(float offset) noexcept {
        scroll_offset_ = std::clamp(finite(offset), 0.0F, max_scroll_offset());
    }

    [[nodiscard]] VirtualListRange visible_range() const noexcept {
        if (item_count_ == 0 || row_height_ <= 0.0F || viewport_height_ <= 0.0F)
            return {};
        const std::size_t first_visible = bounded_index(std::floor(scroll_offset_ / row_height_));
        const std::size_t last_visible = bounded_index(
            std::ceil((scroll_offset_ + viewport_height_) / row_height_));
        const std::size_t first = first_visible > overscan_ ? first_visible - overscan_ : 0;
        const std::size_t extra = std::min(overscan_, item_count_ - last_visible);
        return {first, last_visible + extra};
    }

    // Returns stable content-space row geometry; scrolling does not change it.
    [[nodiscard]] float row_top(std::size_t index) const noexcept {
        if (index >= item_count_ || row_height_ <= 0.0F) return 0.0F;
        return row_height_ * static_cast<float>(index);
    }

    [[nodiscard]] float row_bottom(std::size_t index) const noexcept {
        if (index >= item_count_ || row_height_ <= 0.0F) return 0.0F;
        return row_height_ * static_cast<float>(index + 1);
    }

    [[nodiscard]] float ensure_visible(std::size_t index) noexcept {
        if (index >= item_count_ || row_height_ <= 0.0F || viewport_height_ <= 0.0F) {
            clamp_offset();
            return scroll_offset_;
        }
        const float top = row_top(index);
        const float bottom = row_bottom(index);
        // A row taller than the viewport cannot fit; consistently reveal
        // its leading edge, even for repeated selection/visibility requests.
        if (row_height_ > viewport_height_ || top < scroll_offset_) scroll_offset_ = top;
        else if (bottom > scroll_offset_ + viewport_height_)
            scroll_offset_ = bottom - viewport_height_;
        clamp_offset();
        return scroll_offset_;
    }

    // Directional selection movement clamps at either end and scrolls the
    // selected row into view. Empty lists return no selection.
    [[nodiscard]] bool move_selection(std::size_t& selected, int delta) noexcept {
        if (item_count_ == 0) return false;
        if (selected >= item_count_) selected = item_count_ - 1;
        if (delta < 0) {
            const std::size_t amount = static_cast<std::size_t>(-(static_cast<long long>(delta)));
            selected = amount > selected ? 0 : selected - amount;
        } else if (delta > 0) {
            const std::size_t amount = static_cast<std::size_t>(delta);
            selected = amount >= item_count_ - selected ? item_count_ - 1 : selected + amount;
        }
        (void)ensure_visible(selected);
        return true;
    }

    // Page by complete rows, advancing at least one row for a short viewport.
    [[nodiscard]] bool page_selection(std::size_t& selected, bool forward) noexcept {
        if (item_count_ == 0 || row_height_ <= 0.0F || viewport_height_ <= 0.0F)
            return false;
        const double rows = std::floor(static_cast<double>(viewport_height_) / row_height_);
        const std::size_t page = rows >= static_cast<double>(item_count_)
            ? item_count_ : std::max(std::size_t{1}, static_cast<std::size_t>(rows));
        selected = std::min(selected, item_count_ - 1);
        if (forward)
            selected += std::min(page, item_count_ - 1 - selected);
        else
            selected -= std::min(page, selected);
        (void)ensure_visible(selected);
        return true;
    }

private:
    std::size_t item_count_{};
    float row_height_{};
    float viewport_height_{};
    float scroll_offset_{};
    std::size_t overscan_{};

    [[nodiscard]] static float finite(float value) noexcept {
        if (!std::isfinite(value)) return 0.0F;
        return std::clamp(value, 0.0F, max_dimension);
    }
    [[nodiscard]] static float dimension(float value) noexcept { return finite(value); }
    [[nodiscard]] std::size_t max_item_count() const noexcept {
        if (row_height_ <= 0.0F) return std::numeric_limits<std::size_t>::max();
        const double maximum = static_cast<double>(max_dimension) / row_height_;
        const double size_max = static_cast<double>(std::numeric_limits<std::size_t>::max());
        return maximum >= size_max ? std::numeric_limits<std::size_t>::max()
                                   : static_cast<std::size_t>(maximum);
    }
    [[nodiscard]] std::size_t bounded_index(float value) const noexcept {
        if (!(value > 0.0F)) return 0;
        const double index = std::ceil(static_cast<double>(value));
        return index >= static_cast<double>(item_count_) ? item_count_
                                                         : static_cast<std::size_t>(index);
    }
    void clamp_offset() noexcept {
        scroll_offset_ = std::clamp(scroll_offset_, 0.0F, max_scroll_offset());
    }
};

} // namespace cx::gpui
