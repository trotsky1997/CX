#include "../support/cx/gpui/text_layout.hpp"

#include <cassert>
#include <string_view>

using cx::gpui::TextLayout;

int main() {
    {
        TextLayout layout("ab\r\ncd\n", 0, 4);
        assert(layout.rows().size() == 3);
        assert(layout.rows()[0].byte_begin == 0 && layout.rows()[0].byte_end == 2);
        assert(layout.rows()[0].hard_break);
        assert(layout.rows()[1].byte_begin == 4 && layout.rows()[1].byte_end == 6);
        assert(layout.rows()[2].byte_begin == 7 && layout.rows()[2].byte_end == 7);
        assert(layout.byte_to_position(3).row == 0);
        assert(layout.position_to_byte(1, 1) == 5);
    }
    {
        TextLayout layout("A\xC3\xA9\tZ", 0, 4);
        assert(layout.rows().size() == 1);
        assert(layout.rows()[0].cells == 5); // A, é, two tab cells, Z
        assert(layout.byte_to_position(2).column == 1); // inside é rounds to its leading boundary
        assert(layout.position_to_byte(0, 2) == 3); // tab starts after multibyte glyph
        assert(layout.position_to_byte(0, 3) == 3); // inside tab expansion
        assert(layout.position_to_byte(0, 4) == 4);
    }
    {
        TextLayout layout("abcd", 2, 4);
        assert(layout.rows().size() == 2);
        assert(layout.rows()[0].byte_begin == 0 && layout.rows()[0].byte_end == 2);
        assert(layout.rows()[1].byte_begin == 2 && layout.rows()[1].byte_end == 4);
        assert(layout.byte_to_position(2).row == 1);
        assert(layout.position_to_byte(0, 2) == 2);
    }
    {
        const std::string_view malformed("x\xE2\x28\xA1", 4);
        TextLayout layout(malformed);
        assert(layout.rows()[0].cells == 4); // each malformed byte is one cell
        assert(layout.byte_to_position(2).byte_offset == 2);
    }
}
