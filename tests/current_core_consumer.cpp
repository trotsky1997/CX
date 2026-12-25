// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <cstddef>
#include <cstdio>
#include <memory_resource>
#include <span>
#include <string_view>
#ifdef CX_CORE_HEADER_CONSUMER
#include <cx/core.hpp>
#include <cx/core/error_report.hpp>
#else
import cx.core;
#endif

int main() {
    std::array<std::byte, 256> arena{};
    std::pmr::monotonic_buffer_resource resource(arena.data(), arena.size());
    auto bytes = cx::Buffer::with_size(8, resource);
    auto independent = bytes.clone(cx::Buffer::allocator_type(std::pmr::new_delete_resource()));
    if (!bytes.uses_resource(resource) || independent.uses_resource(resource) ||
        bytes.bytes().size() != 8 || independent.bytes().size() != 8) return 1;
    auto value = cx::try_shr(168u, 2);
    auto error = cx::try_div(1, 0);
    if (!value || *value != 42 || error) return 2;
    if (cx::side_effect_status_name(cx::SideEffectStatus::committed) != "committed") return 3;
    cx::ErrorReport report(error.error(), "private report text");
    std::array<char, 160> sink{};
    auto out = report.format_public_into(std::span<char>{sink});
    auto visible = std::string_view(sink.data(), out.written);
    if (visible.empty() || out.required != out.written ||
        visible.find("private report text") != visible.npos) return 4;
    std::puts("cx.core consumer: 42 / committed / redacted / owned");
}
