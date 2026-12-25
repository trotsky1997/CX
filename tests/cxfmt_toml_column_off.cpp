// SPDX-License-Identifier: Apache-2.0
#include "cxfmt.hpp"
#include <cassert>
int main() {
    using namespace cx::fmt;
    const auto off = parse_config("[style]\ncolumn-limit = 0\n");
    assert(off.ok && off.style.column_limit == 0);
    const auto alias = parse_config("[style]\ncolumnLimit = 0\n");
    assert(alias.ok && alias.style.column_limit == 0);
    const auto enabled = parse_config("[style]\ncolumn-limit = 80\n");
    assert(enabled.ok && enabled.style.column_limit == 80);
    for (const char* config : {
        "[style]\ncolumn-limit = 1\n",
        "[style]\ncolumn-limit = -1\n",
        "[style]\ncolumn-limit = 1001\n",
        "[style]\ncolumn-limit = \"0\"\n",
        "[style]\ncolumn-limit=0\ncolumnLimit=80\n"}) {
        const auto invalid = parse_config(config);
        assert(!invalid.ok && !invalid.diagnostics.empty());
    }
}
