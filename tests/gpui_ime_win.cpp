#include "../support/cx/gpui/ime_win.hpp"

#include <cassert>
#include <string>

int main() {
    using namespace cx::gpui;
    {
        const auto value = ime_utf16_to_utf8(u"", 10);
        assert(value.text.empty() && value.cursor == 0);
    }
    {
        const auto value = ime_utf16_to_utf8(u"abc", 2);
        assert(value.text == "abc" && value.cursor == 2);
    }
    {
        const auto value = ime_utf16_to_utf8(u"A\u00e9\u4e2d", 2);
        assert(value.text == "A\xc3\xa9\xe4\xb8\xad");
        assert(value.cursor == 3);
    }
    {
        const std::u16string text = u"A\U0001f600Z";
        const std::size_t offsets[] = {0, 1, 1, 5, 6, 6};
        for (std::size_t i = 0; i < 6; ++i) {
            const auto value = ime_utf16_to_utf8(text, i);
            assert(value.text == "A\xf0\x9f\x98\x80Z");
            assert(value.cursor == offsets[i]);
        }
    }
    {
        const char16_t units[] = {0xd800, u'x', 0xdc00, 0};
        const auto value = ime_utf16_to_utf8(std::u16string_view(units, 4), 3);
        assert(value.text == std::string("\xef\xbf\xbdx\xef\xbf\xbd\0", 8));
        assert(value.cursor == 7);
    }
#ifdef _WIN32
    {
        WinIme ime;
        assert(ime.handle(nullptr, WM_IME_STARTCOMPOSITION, 0, 0).empty());
        ime.reset();
    }
#endif
}
