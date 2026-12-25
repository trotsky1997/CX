// SPDX-License-Identifier: Apache-2.0
#include <cx/core/buffer.hpp>
#include <cx/core/error_report.hpp>
#include <cx/core/bounded.hpp>
#include <array>
#include <memory_resource>
#include <span>
#include <string_view>
int main() {
    std::array<std::byte,128> arena{};
    std::pmr::monotonic_buffer_resource resource(arena.data(),arena.size());
    auto owner=cx::Buffer::with_size(4,resource);
    if(!owner.uses_resource(resource))return 1;
    auto value=cx::try_shr(168u,2);
    auto error=cx::try_div(1,0);
    if(!value||*value!=42||error)return 2;
    cx::ErrorReport report(error.error(),"private marker");
    std::array<char,120> sink{};
    auto output=report.format_public_into(std::span<char>(sink));
    if(!output.written || output.required!=output.written)return 3;
    std::string_view visible(sink.data(),output.written);
    return visible.find("private marker")!=visible.npos ? 4 : 0;
}
