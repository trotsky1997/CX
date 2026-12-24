#include <cx/gpui/asset_pack.hpp>
#include <cx/gpui/asset_theme.hpp>

#include <cassert>
#include <string_view>

int main() {
    using namespace cx::gpui;

    AssetPack pack;
    constexpr std::string_view json = R"({"appearance":"dark","colors":{"accent":"#12345680"},"spacing":{"md":16},"typography":{"body":15.5}})";
    assert(pack.add_text("theme.json", json));

    auto loaded = load_theme(pack);
    assert(loaded);
    assert(loaded.theme->appearance == Appearance::dark);
    assert(loaded.theme->colors.window.r == Theme::dark().colors.window.r);
    assert(loaded.theme->colors.accent.r == 0x12);
    assert(loaded.theme->colors.accent.g == 0x34);
    assert(loaded.theme->colors.accent.b == 0x56);
    assert(loaded.theme->colors.accent.a == 0x80);
    assert(loaded.theme->spacing.md == 16.0F);
    assert(loaded.theme->typography.body == 15.5F);

    AssetPack default_pack;
    assert(default_pack.add_text("theme.json", "{}"));
    auto defaults = load_theme(default_pack);
    assert(defaults && defaults.theme->appearance == Appearance::light);
    assert(defaults.theme->colors.accent.r == Theme::light().colors.accent.r);

    AssetPack invalid;
    assert(invalid.add_text("theme.json", R"({"spacing":{"md":999}})"));
    auto rejected = load_theme(invalid);
    assert(!rejected);
    assert(!rejected.error.empty());

    AssetPack malformed;
    assert(malformed.add_text("theme.json", "{"));
    assert(!load_theme(malformed));

    AssetPack absent;
    auto missing = load_theme(absent);
    assert(!missing);
    assert(!missing.error.empty());
}
