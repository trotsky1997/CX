// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_includes.hpp"
#include <cassert>
#include <string>
#include <string_view>

int main() {
    using cx::fmt::ByteRange;
    using cx::fmt::plan_include_sort;

    {
        const std::string source = "#include \"z.h\"\r\n#include <b>\r\n#include <a>\r\n#include \"a.h\"\r\n";
        auto plan = plan_include_sort(source);
        assert(plan.edits.size() == 1);
        assert(plan.edits[0].range.begin == 0 && plan.edits[0].range.end == source.size());
        assert(plan.edits[0].replacement == "#include <a>\r\n#include <b>\r\n#include \"a.h\"\r\n#include \"z.h\"\r\n");
    }
    {
        const std::string source = "#include <z>\n\n#include <b>\n#include <a>\n";
        auto plan = plan_include_sort(source);
        assert(plan.edits.size() == 1);
        assert(plan.edits[0].replacement == "#include <a>\n#include <b>\n");
        assert(source.substr(0, plan.edits[0].range.begin) == "#include <z>\n\n");
    }
    {
        const std::string source =
            "#include <z>\n#include <a>\n#if FLAG\n#include <z>\n#include <a>\n#endif\n"
            "// barrier\n#include <z>\n#include <a>\n#define H <x>\n#include <z>\n#include <a>\n";
        auto plan = plan_include_sort(source);
        assert(plan.edits.size() == 4);
        for (const auto& edit : plan.edits)
            assert(edit.replacement == "#include <a>\n#include <z>\n");
    }
    {
        const std::string source = "#include <b>\n#include <a>\n#include <a>\n";
        auto plan = plan_include_sort(source, ByteRange{0, source.size() - 1});
        assert(plan.edits.empty()); // caller range must contain the whole group
        plan = plan_include_sort(source, ByteRange{0, source.size()});
        assert(plan.edits.size() == 1);
        assert(plan.edits[0].replacement == "#include <a>\n#include <a>\n#include <b>\n");
    }
    {
        const std::string source = "#include HEADER\n#include <z> // comment\nimport <x>;\n";
        assert(plan_include_sort(source).edits.empty());
    }
    {
        const std::string source = "#include <z>\n#include <a>";
        const auto plan = plan_include_sort(source);
        assert(plan.edits.size() == 1);
        assert(plan.edits[0].replacement == "#include <a>\n#include <z>");
        assert(plan_include_sort(plan.edits[0].replacement).edits.empty());
        assert(plan_include_sort(source, ByteRange{0, source.size()-1}).edits.empty());
    }
    {
        const std::string source = "#include <z>\r\n#include <b>\n#include <a>";
        const auto plan = plan_include_sort(source);
        assert(plan.edits.size() == 1);
        assert(plan.edits[0].replacement == "#include <a>\r\n#include <b>\n#include <z>");
        assert(plan_include_sort(plan.edits[0].replacement).edits.empty());
    }

    {
        const std::string source =
            "const auto text = R\"tag(\n#include <z>\n#include <a>\n)tag\";\n"
            "/*\n#include <z>\n#include <a>\n*/\n"
            "// cxfmt: off\n#include <z>\n#include <a>\n// cxfmt: on\n"
            "#define CONT \\\n#include <z>\n"
            "#include <z>\n#include <a>\n";
        auto plan = plan_include_sort(source);
        assert(plan.edits.size() == 1);
        const auto real = source.rfind("#include <z>");
        assert(plan.edits[0].range.begin == real);
        assert(plan.edits[0].replacement == "#include <a>\n#include <z>\n");
        assert(plan_include_sort(source, ByteRange{0, real}).edits.empty());
    }

    {
        const std::string source = "\xef\xbb\xbf%:include <z>\r#include <b>\r\n#include <a>";
        const auto plan = plan_include_sort(source);
        assert(plan.edits.size() == 1 && plan.edits.front().range.begin == 3);
        assert(plan.edits.front().replacement == "#include <a>\r#include <b>\r\n%:include <z>");
        assert(plan_include_sort(source, ByteRange{4, source.size()}).edits.empty());
    }
}
