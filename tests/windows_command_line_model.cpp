// SPDX-License-Identifier: Apache-2.0
#include "windows_command_line.hpp"
#include <cassert>
#include <string>
#include <vector>

using namespace cx;

namespace {
void bad(std::u16string_view exe,const std::vector<std::u16string>& args) {
    try {
        (void)windows_command_line(exe,args);
        assert(false && "expected arguments failure");
    } catch (const internal::Failure& error) {
        assert(error.code=="arguments");
    }
}
}

int main() {
    // Exact code-unit spelling: empty, space-containing, quote, trailing slash,
    // ordinary slash, and escaped quote after multiple backslashes.
    assert(windows_quote_argument(u"")==u"\"\"");
    assert(windows_quote_argument(u"a b")==u"\"a b\"");
    assert(windows_quote_argument(u"a\"b")==u"\"a\\\"b\"");
    assert(windows_quote_argument(u"dir\\")==u"\"dir\\\\\"");
    assert(windows_quote_argument(u"a\\b")==u"\"a\\b\"");
    std::u16string before_quote = u"x";
    before_quote.append(2,u'\\');
    before_quote += u'"';
    std::u16string exact = u"\"x";
    exact.append(5,u'\\');
    exact += u"\"\"";
    assert(windows_quote_argument(before_quote)==exact);
    const std::vector<std::u16string> args{u"",u"literal space",u"a&b|c"};
    assert(windows_command_line(u"C:/program files/app.exe",args)==
           u"\"C:/program files/app.exe\" \"\" \"literal space\" \"a&b|c\"");

    // UTF-16 code units, not Linux wchar_t size or Unicode scalar count.
    const auto face = u"\U0001F642";
    assert(std::u16string_view(face).size()==2);
    std::u16string suffix(32758,u'a');
    suffix += face;
    auto limit = windows_command_line(u"x",std::vector<std::u16string>{suffix});
    assert(limit.size()==32766);
    suffix += u'a';
    bad(u"x",{suffix});
    bad(u"",{});
    bad(std::u16string{u'x',u'\0',u'y'},{});
    bad(u"x",{std::u16string{u'a',u'\0',u'b'}});
}
