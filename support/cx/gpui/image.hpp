#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace cx::gpui {

class OwnedImage;
struct Image {
    std::uint32_t width;
    std::uint32_t height;
    std::vector<std::byte> rgba;
};

class ImageStore {
public:
    static constexpr std::size_t default_byte_budget = 64u * 1024u * 1024u;
    static constexpr std::size_t default_count_limit = 4096;

    explicit ImageStore(std::size_t byte_budget = default_byte_budget,
                        std::size_t count_limit = default_count_limit) noexcept
        : byte_budget_(byte_budget), count_limit_(count_limit) {}
    // A copied store is an independent pixel snapshot, not a copy of another
    // store's ownership pins. Existing leases keep their original identity.
    ImageStore(const ImageStore& other)
        :byte_budget_(other.byte_budget_),count_limit_(other.count_limit_),bytes_(other.bytes_),
         next_id_(other.next_id_),images_(other.images_) {}
    ImageStore& operator=(const ImageStore& other) {
        if(this==&other) return *this;
        if(!pins_.empty()) throw std::logic_error("cannot replace an ImageStore with retained image leases");
        ImageStore replacement(other);
        byte_budget_=replacement.byte_budget_; count_limit_=replacement.count_limit_;
        bytes_=replacement.bytes_; next_id_=replacement.next_id_;
        images_.swap(replacement.images_); return *this;
    }

    [[nodiscard]] std::optional<std::uint64_t> insert(
        std::uint32_t width, std::uint32_t height,
        std::span<const std::byte> rgba) {
        if (width == 0 || height == 0) {
            return std::nullopt;
        }

        constexpr auto max_size = std::numeric_limits<std::size_t>::max();
        const auto w = static_cast<std::size_t>(width);
        const auto h = static_cast<std::size_t>(height);
        if (w > max_size / h || w * h > max_size / 4) {
            return std::nullopt;
        }
        const std::size_t expected = w * h * 4;
        if (rgba.size() != expected || images_.size() >= count_limit_ ||
            expected > byte_budget_ - bytes_) {
            return std::nullopt;
        }
        if (next_id_ == 0) {
            return std::nullopt;
        }

        const std::uint64_t id = next_id_;
        Image image{width, height, std::vector<std::byte>(rgba.begin(), rgba.end())};
        images_.emplace(id, std::move(image));
        bytes_ += expected;
        next_id_ = id == std::numeric_limits<std::uint64_t>::max() ? 0 : id + 1;
        return id;
    }

    [[nodiscard]] const Image* find(std::uint64_t id) const noexcept {
        const auto it = images_.find(id);
        return it == images_.end() ? nullptr : &it->second;
    }

    bool erase(std::uint64_t id) {
        const auto it = images_.find(id);
        if (it == images_.end() || pins_.contains(id)) {
            return false;
        }
        bytes_ -= it->second.rgba.size();
        images_.erase(it);
        return true;
    }

    void clear() {
        // Retained Element/Scene leases keep their store entries available.
        for(auto image=images_.begin();image!=images_.end();) {
            if(pins_.contains(image->first)) { ++image; continue; }
            bytes_-=image->second.rgba.size();
            image=images_.erase(image);
        }
    }

    [[nodiscard]] std::size_t bytes() const noexcept { return bytes_; }

private:
    friend class OwnedImage;
    bool pin(std::uint64_t id) {
        if(!images_.contains(id)) return false;
        auto& count=pins_[id];
        if(count==std::numeric_limits<std::size_t>::max()) return false;
        ++count; return true;
    }
    void unpin(std::uint64_t id) noexcept {
        const auto pin=pins_.find(id);
        if(pin!=pins_.end() && --pin->second==0) pins_.erase(pin);
    }
    std::size_t byte_budget_;
    std::size_t count_limit_;
    std::size_t bytes_ = 0;
    std::uint64_t next_id_ = 1;
    std::unordered_map<std::uint64_t, Image> images_;
    std::unordered_map<std::uint64_t,std::size_t> pins_;
};

} // namespace cx::gpui
