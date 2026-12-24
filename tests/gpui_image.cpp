#include "cx/gpui/image.hpp"

#include <array>
#include <cassert>
#include <cstddef>

int main() {
    using cx::gpui::ImageStore;
    constexpr std::array<std::byte, 8> pixels{
        std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4},
        std::byte{5}, std::byte{6}, std::byte{7}, std::byte{8}};

    ImageStore store(8, 2);
    auto first = store.insert(1, 2, pixels);
    assert(first && *first != 0);
    assert(store.bytes() == pixels.size());

    auto* image = store.find(*first);
    assert(image != nullptr);
    assert(image->width == 1 && image->height == 2);
    assert(image->rgba.size() == pixels.size());
    assert(image->rgba[3] == std::byte{4});

    auto rejected = store.insert(2, 1, pixels);
    assert(!rejected); // byte budget is full
    assert(!store.insert(0, 2, pixels));
    assert(!store.insert(1, 2, std::span<const std::byte>(pixels.data(), 7)));
    assert(store.bytes() == pixels.size());

    assert(store.erase(*first));
    assert(!store.erase(*first));
    assert(store.find(*first) == nullptr);
    auto second = store.insert(1, 2, pixels);
    assert(second && *second > *first);

    store.clear();
    assert(store.bytes() == 0);
    assert(store.find(*second) == nullptr);
    auto third = store.insert(1, 2, pixels);
    assert(third && *third > *second);

    ImageStore count_limited(1024, 1);
    assert(count_limited.insert(1, 2, pixels));
    assert(!count_limited.insert(1, 2, pixels));
}
