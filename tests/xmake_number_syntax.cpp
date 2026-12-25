// SPDX-License-Identifier: Apache-2.0
#include "xmake_lua.hpp"
#include <cassert>
using namespace cx::migration::xmake;
int main() {
    cx::Options options;
    options.arg = "xmake";
    cx::migration::Context context(cx::fs::current_path(), options);
    auto ast = parse("xmake.lua", "local x = 0XfF, .5, 1., 2e+3, 1E-2\n"
                                  "local y = 1 .. 2\n"
                                  "target(\"probe\")\n"
                                  "if false then local z = 1e9 end\n", context);
    assert(ast.tag == Tag::block && ast.children.size() == 4);
    const auto &numbers = ast.children[0].children;
    assert(numbers.size() == 5);
    const cx::Strings expected{"0XfF", ".5", "1.", "2e+3", "1E-2"};
    for (size_t i = 0; i < expected.size(); ++i)
        assert(numbers[i].tag == Tag::number && numbers[i].text == expected[i] && numbers[i].at.line == 1);
    const auto &concat = ast.children[1].children[0];
    assert(concat.tag == Tag::binary && concat.text == ".." &&
           concat.children[0].text == "1" && concat.children[1].text == "2");
    assert(ast.children[2].tag == Tag::call && ast.children[2].children[0].text == "target");
    assert(ast.children[3].tag == Tag::condition);

    auto rejects = [&](const std::string &literal, const char *id, const char *message) {
        bool failed = false;
        try { (void)parse("xmake.lua", "\nif false then local bad = " + literal + " end\n", context); }
        catch (const cx::internal::Failure &e) {
            assert(e.code == id);
            const auto &diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "xmake.lua" && diag.at("line") == 2 && diag.at("column") == 27);
            assert(diag.at("message") == message);
            failed = true;
        }
        assert(failed);
    };
    rejects("0x", "migration-syntax", "Lua hexadecimal literal requires a digit");
    rejects("1e", "migration-syntax", "Lua decimal exponent requires a digit");
    rejects("1e+", "migration-syntax", "Lua decimal exponent requires a digit");
    rejects("1E-", "migration-syntax", "Lua decimal exponent requires a digit");
    rejects("0x1.2p3", "migration-unsupported", "hexadecimal floating literals are unsupported in CX's xmake subset");
    rejects("0X1P2", "migration-unsupported", "hexadecimal floating literals are unsupported in CX's xmake subset");
}
