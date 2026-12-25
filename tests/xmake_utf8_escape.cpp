// SPDX-License-Identifier: Apache-2.0
#include "xmake_lua.hpp"
#include <cassert>

using namespace cx::migration::xmake;
int main() {
    cx::Options options;
    options.arg = "xmake";
    cx::migration::Context context(cx::fs::current_path(), options);
    const auto ast = parse("xmake.lua",
        R"lua(local s = "\u{41}", "\u{0000e9}", '\u{4e2d}', "\u{1F600}", "\u{10ffff}"
target("app")
add_files("src/\u{4e2d}.cpp")
local s2 = "prefix\u{41}\n\x42"
local literal = [[\u{41}]]
)lua", context);
    assert(ast.children.size() == 5);
    const auto& literals = ast.children[0].children;
    const cx::Strings expected{"A", "\xc3\xa9", "\xe4\xb8\xad", "\xf0\x9f\x98\x80",
                               "\xf4\x8f\xbf\xbf"};
    assert(literals.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        assert(literals[i].tag == Tag::literal && literals[i].text == expected[i]);
    }
    assert(ast.children[2].tag == Tag::call &&
           ast.children[2].children[1].text == "src/\xe4\xb8\xad.cpp");
    assert(ast.children[3].children[0].text == "prefixA\nB");
    assert(ast.children[4].children[0].text == R"(\u{41})");

    auto rejects = [&](const std::string& escaped, const char* category) {
        bool rejected = false;
        try { (void)parse("xmake.lua", "\nlocal s = \"" + escaped + "\"\n", context); }
        catch (const cx::internal::Failure& error) {
            assert(error.code == category);
            const auto& diag = error.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "xmake.lua" && diag.at("line") == 2 &&
                   diag.at("column") == 11);
            rejected = true;
        }
        assert(rejected);
    };
    for (const auto* invalid : {R"(\u41)", R"(\u{})", R"(\u{xyz})", R"(\u{41)"})
        rejects(invalid, "migration-syntax");
    for (const auto* unsupported : {R"(\u{0})", R"(\u{D800})", R"(\u{DFFF})",
                                    R"(\u{110000})", R"(\u{FFFFFFFFFFFF})"})
        rejects(unsupported, "migration-unsupported");
}
