// SPDX-License-Identifier: Apache-2.0
#include <cx/core/text.hpp>
#include <cx/gpui/asset_pack.hpp>

#include <array>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {
constexpr char staged_resource[] = "resources/themes/default.json";
constexpr char asset_name[] = "themes/default.json";
constexpr std::size_t byte_limit = cx::gpui::AssetPack::default_byte_budget;

int fail(const char* reason) {
    std::cout << "{\"ok\":false,\"resource\":\"themes/default.json\",\"error\":\""
              << reason << "\"}\n";
    return 1;
}
}

int main(int argc,char** argv) {
    if(argc>2) return fail("invalid_arguments");
    const auto filename=argc==2?std::filesystem::path(argv[1]):
        std::filesystem::absolute(argv[0]).parent_path()/staged_resource;
    std::ifstream input(filename, std::ios::binary);
    if (!input) return fail("resource_open_failed");

    std::string text;
    std::array<char, 4096> buffer{};
    while (input) {
        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto count = static_cast<std::size_t>(input.gcount());
        if (count > byte_limit - text.size()) return fail("resource_too_large");
        text.append(buffer.data(), count);
    }
    if (input.bad() || !input.eof()) return fail("resource_read_failed");

    const auto checked = cx::TextView::check(text);
    if (!checked) return fail("invalid_utf8");

    cx::gpui::AssetPack pack;
    if (!pack.add_text(asset_name, std::string_view(text)))
        return fail("asset_rejected");

    const auto encoded = pack.write();
    const auto loaded = cx::gpui::AssetPack::read(encoded);
    if (!loaded) return fail("asset_pack_read_failed");
    const auto content = loaded->text(asset_name);
    if (!content) return fail("text_asset_missing");

    std::cout << "{\"ok\":true,\"resource\":\"themes/default.json\",\"kind\":\"text\",\"bytes\":"
              << content->size() << "}\n";
    return 0;
}
