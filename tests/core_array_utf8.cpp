// SPDX-License-Identifier: Apache-2.0
#include <cx/core/path.hpp>
#include <utility>

namespace {
constexpr bool view_contracts() {
    auto interior = cx::TextView::check("a\0b");
    auto multiple = cx::TextView::check("a\0\0");
    auto empty = cx::TextView::check("");
    const char raw[3] = {'a', 'b', 'c'};
    const char single[1] = {'z'};
    auto bounded = cx::TextView::check(raw);
    auto one = cx::TextView::check(single);
    const char scalar[4] = {char(0xf0), char(0x9f), char(0x92), char(0xa9)};
    const char truncated[3] = {char(0xf0), char(0x9f), char(0x92)};
    auto utf8 = cx::TextView::check(scalar);
    auto bad = cx::TextView::check(truncated);
    return interior && interior->byte_size() == 3 && interior->utf8()[1] == '\0' &&
           interior->utf8()[2] == 'b' && multiple && multiple->byte_size() == 3 &&
           multiple->code_points() == 3 && empty && empty->empty() &&
           bounded && bounded->byte_size() == 3 && one && one->byte_size() == 1 &&
           utf8 && utf8->byte_size() == 4 && utf8->code_points() == 1 &&
           !bad && bad.error().kind() == cx::TextErrorCode::invalid_utf8 &&
           bad.error().byte_offset() == 0;
}
static_assert(view_contracts());
static_assert(sizeof(cx::Error) == 2);
struct TemporaryText { char bytes[3] = {'a', '\0', 'b'}; };
struct TemporaryPath { char bytes[2] = {'x', 'y'}; };

bool owner_contracts() {
    auto text = cx::Text::from_utf8("a\0b");
    auto multiple = cx::Text::from_utf8("a\0\0");
    auto empty = cx::Text::from_utf8("");
    if (!text || text->byte_size() != 3 || text->utf8()[1] != '\0' ||
        text->utf8()[2] != 'b' || !multiple || multiple->byte_size() != 3 ||
        !empty || !empty->empty()) return false;
    auto copied_temporary = cx::Text::from_utf8(TemporaryText{}.bytes);
    auto copied_path = cx::Path::from_utf8(TemporaryPath{}.bytes);
    if (!copied_temporary || copied_temporary->byte_size() != 3 ||
        copied_temporary->utf8()[2] != 'b' || !copied_path) return false;
    auto copied_path_text = copied_path->to_text();
    if (!copied_path_text || copied_path_text->utf8().compare("xy") != 0) return false;
    const char raw[3] = {'a', 'b', 'c'};
    auto raw_text = cx::Text::from_utf8(raw);
    auto raw_path = cx::Path::from_utf8(raw);
    if (!raw_text || raw_text->byte_size() != 3 || !raw_path) return false;
    auto raw_path_text = raw_path->to_text();
    if (!raw_path_text || raw_path_text->utf8().compare("abc") != 0) return false;
    auto path = cx::Path::from_utf8("a\0b");
    auto path_multiple = cx::Path::from_utf8("a\0\0");
    auto empty_path = cx::Path::from_utf8("");
    const char prefix[5] = {char(0xc3), char(0xa9), '\0', 'x', '\0'};
    auto unicode_nul = cx::Path::from_utf8(prefix);
    if (path || path.error().kind() != cx::PathErrorCode::embedded_nul ||
        !path.error().has_offset() || path.error().offset() != 1 || path_multiple ||
        path_multiple.error().offset() != 1 || !empty_path || !empty_path->empty() ||
        unicode_nul || unicode_nul.error().kind() != cx::PathErrorCode::embedded_nul ||
        unicode_nul.error().offset() != 2) return false;
    const char scalar[4] = {char(0xf0), char(0x9f), char(0x92), char(0xa9)};
    const char truncated[3] = {char(0xf0), char(0x9f), char(0x92)};
    auto scalar_text = cx::Text::from_utf8(scalar);
    auto scalar_path = cx::Path::from_utf8(scalar);
    auto bad_text = cx::Text::from_utf8(truncated);
    auto bad_path = cx::Path::from_utf8(truncated);
    if (!scalar_text || scalar_text->byte_size() != 4 || scalar_text->code_points() != 1 ||
        !scalar_path || bad_text || bad_text.error().byte_offset() != 0 ||
        bad_path || bad_path.error().kind() != cx::PathErrorCode::invalid_utf8 ||
        bad_path.error().offset() != 0) return false;
    auto scalar_path_text = scalar_path->to_text();
    if (!scalar_path_text || scalar_path_text->byte_size() != 4) return false;
    // Erasing the bound deliberately preserves the existing C-string contract.
    const char *erased = "a\0b";
    auto erased_text = cx::Text::from_utf8(erased);
    auto erased_path = cx::Path::from_utf8(erased);
    auto explicit_text = cx::Text::from_utf8(std::string_view(erased, 3));
    auto explicit_path = cx::Path::from_utf8(std::string_view(erased, 3));
    return erased_text && erased_text->byte_size() == 1 && erased_path &&
           explicit_text && explicit_text->byte_size() == 3 && !explicit_path &&
           explicit_path.error().offset() == 1;
}
} // namespace
int main() { return view_contracts() && owner_contracts() ? 0 : 1; }
