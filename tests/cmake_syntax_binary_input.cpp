// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>

using namespace cx::migration::cmake;
int main() {
    auto code = parse("#[=[comment with )]=]\nSET(A [=[\n#literal )\n]=])\n"
                      "set(B \"two\\\nlines\")\nif(ON)\nset(C 1)\nelse()\nset(C 2)\nendif()\n",
                      "CMakeLists.txt");
    assert(code.size() == 7);
    assert(code[0].name == "set" && code[0].at.line == 2);
    assert(code[0].args[1].form == Form::bracket && code[0].args[1].text == "#literal )\n");
    assert(code[1].args[1].form == Form::quoted && code[1].args[1].text == "twolines");
    assert(code[2].name == "if" && code[2].next == 4 && code[2].end == 6);
    assert(code[4].name == "else" && code[4].next == 6);
    assert(parse("", "CMakeLists.txt").empty());

    auto reject = [](const std::string &before, const std::string &after, int row, int col) {
        const std::string text = before + '\0' + after;
        bool failed = false;
        try { (void)parse(text, "CMakeLists.txt"); }
        catch (const cx::internal::Failure &e) {
            assert(e.code == "migration-syntax");
            const auto &diag = e.evidence.at("diagnostics").at(0);
            assert(diag.at("file") == "CMakeLists.txt");
            assert(diag.at("line") == row && diag.at("column") == col);
            assert(diag.at("message") == "NUL in CMake input");
            failed = true;
        }
        assert(failed);
    };
    reject("", "set(A 1)", 1, 1);
    reject("set(A 1)\n", "set(B 2)", 2, 1);
    reject("# comment ", "\nset(B 2)", 1, 11);
    reject("set(X [=[\nhello", "]=])", 2, 6);
    reject("set(X \"ab", "cd\")", 1, 10);
}
