// SPDX-License-Identifier: Apache-2.0
#include "editor_call_signature_overloads.hpp"
#include <cassert>

using cx::editor::Json;
using cx::editor::signature_from_overloads;
using cx::editor::string;

int main() {
    const string text = "f(x)";
    const Json function_type = {
        {"provider", "cxc"}, {"reportTypeId", 7}, {"typeKindName", "function"},
        {"elementSpelling", "int"}, {"parameterSpellings", Json::array({"int", "const char *"})}
    };
    const Json document = {{"overloads", Json::array({
        {{"range", {{"start", {{"line", 0}, {"character", 0}}},
                    {"end", {{"line", 0}, {"character", 1}}}}},
         {"name", "f"}, {"type", function_type}, {"selected", true}}
    })}};

    // Compiler-selected identity is required. A same-spelled lexical type is
    // never enough to produce a signature.
    const Json other_type = {{"provider", "cxc"}, {"reportTypeId", 8}};
    assert(signature_from_overloads(document, text, 0, "f", 1, other_type).is_null());

    const Json result = signature_from_overloads(document, text, 0, "f", 1, function_type);
    assert(result.is_object());
    assert(result["activeSignature"] == 0);
    assert(result["activeParameter"] == 1);
    assert(result["signatures"].size() == 1);
    assert(result["signatures"][0]["label"] == "int f(int, const char *)");
    assert(result["signatures"][0]["parameters"][1]["label"] == "const char *");

    // No explicit candidate records means no guessed overload result.
    assert(signature_from_overloads(Json::object(), text, 0, "f", 0, function_type).is_null());
    return 0;
}
