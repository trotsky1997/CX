#include "cxlint_facts.hpp"

#include <cassert>

int main() {
    using cx::Json;
    const Json report = Json::parse(R"json({
      "units":[{"diagnostics":[
        {"code":"-Wconversion","severity":"warning","message":"narrowing","source":"a.cpp","line":4,"column":9,"columnUnit":"byte","fact":{"kind":"conversion","from":"long","to":"int"}},
        {"code":"CX201","severity":"error","message":"constraint failed","source":"a.cpp","line":5,"column":2,"fact":{"kind":"constraint","expression":"T"}},
        {"code":"-Wconversion","severity":"warning","message":"narrowing","source":"a.cpp","line":4,"column":9,"columnUnit":"byte","fact":{"kind":"conversion","from":"long","to":"int"}},
        {"code":"-Wunused-variable","severity":"warning","message":"unused","source":"a.cpp","line":8,"column":1,"displaySelection":"hidden"},
        {"code":"-Wdeleted-copy","severity":"error","message":"copy unavailable","source":"a.cpp","line":10,"fact":{"kind":"deleted-copy","function":"T::T"},"provider":"CXC"}
      ]}],
      "diagnostics":[{"code":"-Wconversion","severity":"warning","message":"narrowing","source":"a.cpp","line":4,"column":9,"columnUnit":"byte","fact":{"kind":"conversion","from":"long","to":"int"}}]
    })json");

    const auto findings = cx::lint::compiler_findings(report);
    assert(findings.is_array() && findings.size() == 4);
    assert(findings[0]["rule"] == "-Wconversion");
    assert(findings[0]["category"] == "conversion");
    assert(findings[0]["diagnostic"]["fact"]["to"] == "int");
    assert(findings[1]["category"] == "constraint");
    assert(findings[2]["message"] == "unused");
    assert(findings[3]["provider"] == "CXC");
    assert(findings[3]["category"] == "ownership");

    assert(cx::lint::compiler_findings(Json(nullptr)).empty());
    const Json malformed = Json::parse(R"json({"units":[null,{"diagnostics":[null,{}, {"code":"-Wshadow"}, {"code":"CX1","message":"ok"}]}],"diagnostics":{}})json");
    const auto sparse = cx::lint::compiler_findings(malformed);
    assert(sparse.size() == 1);
    assert(sparse[0]["rule"] == "CX1");
    assert(sparse[0]["severity"].get<std::string>().empty());
    assert(sparse[0]["source"].get<std::string>().empty());
}
