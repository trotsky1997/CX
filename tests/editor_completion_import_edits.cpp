// SPDX-License-Identifier: Apache-2.0
#include "editor_advanced_test.hpp"
#include "../src/editor_completion_import_edits.hpp"
using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;
int main() { return run([] {
    const Json header{{"kind", "header"}, {"name", "cx/math.hpp"}, {"style", "angle"}};
    const string source = "#include <base.hpp> // 😀\r\nint main() { sum; }\r\n";
    const auto begin = source.find("sum");
    const auto added = completion_import_edits(source, header, begin, begin + 3);
    require(added.available && added.additional["newText"] == "#include <cx/math.hpp>\r\n", "header edit preserves the actual CRLF buffer");
    require(added.additional["range"] == range(source, source.find('\n') + 1, source.find('\n') + 1), "additional edit uses real UTF-16 positions after supplementary characters");
    const string present = "#include <cx/math.hpp>\nint main() { sum; }\n";
    const auto included = completion_import_edits(present, header, present.find("sum"), present.find("sum") + 3);
    require(included.available && included.additional.is_null() && included.main_prefix.empty(), "unconditional exact header declaration is reused");
    const auto quoted = completion_import_edits(present, {{"header", "\"cx/math.hpp\""}}, present.find("sum"), present.find("sum") + 3);
    require(quoted.available && !quoted.additional.is_null(), "quoted and angle header search semantics are not merged");
    const string ordinary = "summation";
    const auto same = completion_import_edits(ordinary, header, 0, ordinary.size());
    require(same.available && same.additional.is_null() && same.main_prefix == "#include <cx/math.hpp>\n", "coincident edits are composed instead of overlapping");
    const string module = "module;\n#include <base.hpp>\nexport module demo;\nint main() { sum; }\n";
    const auto position = module.find("sum");
    const auto global = completion_import_edits(module, header, position, position + 3);
    require(global.available && global.additional["range"]["start"]["line"] == 2, "headers stay in the real global module fragment");
    const Json imported{{"kind", "module"}, {"name", "cx.math"}};
    const auto named = completion_import_edits(module, imported, position, position + 3);
    require(named.available && named.additional["newText"] == "import cx.math;\n" && named.additional["range"]["start"]["line"] == 3,
        "named-module import is placed after the module declaration");
    const string no_global = "export module demo;\nint main() { sum; }\n";
    require(!completion_import_edits(no_global, header, no_global.find("sum"), no_global.find("sum") + 3).available,
        "header insertion does not invent a missing global module fragment");
    require(completion_import_edits(no_global, imported, no_global.find("sum"), no_global.find("sum") + 3).available,
        "explicit module imports use the supported module preamble");
    const string conditional = "#if FEATURE\n#include <cx/math.hpp>\n#endif\nint main() { sum; }\n";
    require(!completion_import_edits(conditional, header, conditional.find("sum"), conditional.find("sum") + 3).available,
        "conditional include is not asserted to be active");
    const string module_present = "export module demo;\nexport import cx.math;\nint main() { sum; }\n";
    const auto existing = completion_import_edits(module_present, imported, module_present.find("sum"), module_present.find("sum") + 3);
    require(existing.available && existing.additional.is_null(), "an explicit existing exported import needs no duplicate edit");
    require(!completion_import_edits(source, {{"kind", "header"}, {"name", "bad\n#include <other>"}}, begin, begin + 3).available,
        "origin spelling cannot become another source directive");
    const string guarded = "#ifndef GUARD\n#define GUARD\nint main() { sum; }\n#endif\n";
    require(!completion_import_edits(guarded, header, guarded.find("sum"), guarded.find("sum") + 3).available,
        "unsupported header guards stay an explicit insertion limitation");
}); }
