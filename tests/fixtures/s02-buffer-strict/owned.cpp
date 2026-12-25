// SPDX-License-Identifier: Apache-2.0
#include <cx/core/buffer.hpp>
#include <memory_resource>
#include <new>

int main() {
    std::pmr::monotonic_buffer_resource resource;
    auto owner = cx::Buffer::with_size(4, resource);
    {
        auto item = owner.try_at(2);
        if (!item) return 1;
        item->get() = std::byte{42};
    }
    auto independent = owner.copy_slice(1,2);
    if (!independent) return 2;
    auto transferred = std::move(independent.value());
    cx::Buffer copy;
    copy = std::move(transferred);
    if (!copy.uses_resource(resource)) return 3;
    transferred = cx::Buffer::with_size(1);
    if (transferred.size()!=1) return 12;
    if (owner.copy_slice(-1, 1)) return 4;
    {
        const auto& observed = owner;
        const auto slice = observed.slice(1,2);
        if (!slice) return 5;
        if (slice.value().size()!=2) return 6;
    }
    owner.clear();
    if (!owner.empty()) return 7;
    const auto item = copy.try_at(1);
    if (!item) return 8;
    if (item->get()!=std::byte{42}) return 9;

    // Real upstream allocation failure, no fallback and unchanged empty owner.
    std::pmr::monotonic_buffer_resource exhausted(std::pmr::null_memory_resource());
    cx::Buffer bounded(exhausted);
    try {
        bounded.reserve(128);
        return 10;
    } catch (const std::bad_alloc&) {
        if (!bounded.empty() || !bounded.uses_resource(exhausted)) return 11;
    }
    return 0;
}
