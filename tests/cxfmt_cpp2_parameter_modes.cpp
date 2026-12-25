// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_cpp2_parameter_modes.hpp"

#include <stdexcept>
#include <string>
#include <string_view>

namespace {
std::string apply_plan_edits(std::string_view source, const std::vector<cx::fmt::Edit>& edits) {
    std::string result(source);
    for (auto it = edits.rbegin(); it != edits.rend(); ++it)
        result.replace(it->range.begin, it->range.end - it->range.begin, it->replacement);
    return result;
}

void expect(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string(message));
}
} // namespace

int main() {
    using cx::fmt::detail::plan_cpp2_parameter_modes;

    const std::string mixed = "f:(in x:int,inout y:ns::T,out z:int=make(a,b),move q:T,copy r:T,forward s:T)->int={};\n";
    const std::string formatted = "f: (in x: int, inout y: ns::T, out z: int = make(a,b), move q: T, copy r: T, forward s: T) ->int={};\n";
    auto result = plan_cpp2_parameter_modes(mixed);
    expect(result.supported && result.changed, "mixed mode declaration should be supported and changed");
    expect(apply_plan_edits(mixed, result.edits) == formatted, "mixed modes and nested default expression formatting");

    const std::string contract = "f:(in x:int) pre(x>0) post(result>0)={};\n";
    result = plan_cpp2_parameter_modes(contract);
    expect(result.supported && apply_plan_edits(contract, result.edits) == "f: (in x: int) pre(x>0) post(result>0)={};\n",
           "contracts should remain intact");

    for (const std::string protected_source : {
             "f:(in x:int=call(1,2)); // keep spacing\n",
             "f:(in x:string=\"a, b\");\n",
             "#define KEEP(x) x  +  1\nf:(out x:int);\n"}) {
        result = plan_cpp2_parameter_modes(protected_source);
        if (protected_source.find("//") != std::string::npos || protected_source[0] == '#')
            expect(!result.supported && result.edits.empty(), "comments and directives should be protected");
        else
            expect(result.supported, "strings and nested defaults should be recognized");
    }

    for (const std::string unsupported : {
             "f:(in x:int,\n out y:int);\n",
             "f:(in x:int,\r\n out y:int);\r\n",
             "f:(in x:int[);\n"}) {
        result = plan_cpp2_parameter_modes(unsupported);
        expect(!result.supported && result.edits.empty(), "multiline or malformed declaration must not plan edits");
    }
    result = plan_cpp2_parameter_modes("f:(in x:int);\n");
    expect(result.supported && result.changed, "parameter declaration should be formatted");
    const auto normal = cx::fmt::format("f:(in x:int,y:T);\n", cx::fmt::Language::cpp2, {});
    expect(normal.ok && normal.text == "f: (in x: int, y: T);\n", "normal Cpp2 formatter should format mixed explicit and default modes");
    const auto stable = apply_plan_edits("f: (in x: int);\n", plan_cpp2_parameter_modes("f: (in x: int);\n").edits);
    expect(stable == "f: (in x: int);\n", "formatted declaration should be stable");
}
