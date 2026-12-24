#include "cx/gpui/file_dialog.hpp"

#include <cassert>
#include <vector>

int main() {
    using cx::gpui::FileDialogFilter;
    using cx::gpui::build_file_dialog_filter;

    const std::vector<char16_t> expected{
        u"Images"[0], u"Images"[1], u"Images"[2], u"Images"[3], u"Images"[4], u"Images"[5],
        u'\0', u'*', u'.', u'p', u'n', u'g', u';', u'*', u'.', u'j', u'p', u'g', u'\0', u'\0'};
    assert(build_file_dialog_filter({FileDialogFilter{"Images", {"png", "jpg"}}}) == expected);

    const auto all_files = build_file_dialog_filter({});
    const std::vector<char16_t> all_expected{
        u'A', u'l', u'l', u' ', u'f', u'i', u'l', u'e', u's', u'\0',
        u'*', u'.', u'*', u'\0', u'\0'};
    assert(all_files == all_expected);
    return 0;
}
