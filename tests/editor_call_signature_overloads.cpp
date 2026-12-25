// SPDX-License-Identifier: Apache-2.0
#include "editor_call_signature_overloads.hpp"
#include <cassert>

using cx::Json;
using cx::editor::signature_from_overloads;
using cx::string;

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

    // A repeated display signature can be the explicitly selected compiler
    // record. Retaining the earlier display row must not lose its selection.
    auto grouped = document;
    auto original = grouped["overloads"][0];
    original["selected"] = false;
    original["overloadGroupId"] = "f-group";
    auto alternate = original;
    alternate["type"]["reportTypeId"] = 8;
    alternate["type"]["parameterSpellings"] = Json::array({"short"});
    auto same_label = original;
    same_label["type"]["reportTypeId"] = 9;
    auto selected = original;
    selected["selected"] = true;
    grouped["overloads"] = Json::array({alternate, same_label, selected});
    auto duplicate = signature_from_overloads(grouped, text, 0, "f", 1, function_type);
    assert(duplicate["signatures"].size() == 2);
    assert(duplicate["signatures"][0]["label"] == "int f(short)");
    assert(duplicate["signatures"][1]["label"] == "int f(int, const char *)");
    assert(duplicate["activeSignature"] == 1);
    assert(duplicate["activeParameter"] == 1);
    grouped["overloads"][2]["selected"] = false;
    duplicate = signature_from_overloads(grouped, text, 0, "f", 1, function_type);
    assert(duplicate["activeSignature"] == 0 && duplicate["activeParameter"] == 0);

    // Two incompatible group identities for the same reported callee are
    // ambiguous; neither group is silently chosen by input order.
    auto conflicting = original;
    conflicting["overloadGroupId"] = "other-group";
    grouped["overloads"] = Json::array({original, alternate, conflicting});
    assert(signature_from_overloads(grouped, text, 0, "f", 1, function_type).is_null());
    grouped["overloads"] = Json::array({conflicting, alternate, original});
    assert(signature_from_overloads(grouped, text, 0, "f", 1, function_type).is_null());
    auto absent = original;
    absent["overloadGroupId"] = nullptr;
    grouped["overloads"] = Json::array({alternate, original, absent});
    assert(signature_from_overloads(grouped, text, 0, "f", 1, function_type)["signatures"].size() == 2);

    // No explicit candidate records means no guessed overload result.
    assert(signature_from_overloads(Json::object(), text, 0, "f", 0, function_type).is_null());
    return 0;
}
