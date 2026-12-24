// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_native_type_decomposition.hpp"
#include <cassert>
using namespace cx;
using namespace cx::editor;

namespace {
Session fixture() {
    Session session;
    session.snapshot = 17;
    const string uri = "file:///main.cpp";
    session.documents[uri] = {{"uri", uri}, {"version", 4}, {"text", "int value;\n"}};
    Json report{{"format", "cxc.editor-facts.v1"}, {"unit", "unit-a"},
        {"types", Json::array({
            {{"id", 1}, {"kind", 0}, {"typeKindName", "fundamental"}, {"cv", 1},
             {"cppSpelling", "const int"}, {"cpp2Spelling", "i32"}},
            {{"id", 2}, {"kind", 9}, {"typeKindName", "array"}, {"element", 1},
             {"typeAttributes", {{"arrayBoundKind", "known"}, {"arrayBound", 4}}}},
            {{"id", 3}, {"kind", 5}, {"typeKindName", "pointer"}, {"cv", 2}, {"element", 2}},
            {{"id", 4}, {"kind", 6}, {"typeKindName", "lvalue-reference"}, {"element", 3}},
            {{"id", 5}, {"kind", 8}, {"typeKindName", "member-pointer"}, {"element", 1}, {"owner", 6}},
            {{"id", 6}, {"kind", 1}, {"typeKindName", "class"}, {"cppSpelling", "Owned"}},
            {{"id", 7}, {"kind", 9}, {"typeKindName", "array"}, {"element", 1},
             {"typeAttributes", {{"arrayBoundKind", "dependent"}}}},
            {{"id", 8}, {"kind", 7}, {"cv", "none"}, {"element", 9}},
            {{"id", 9}, {"kind", 5}, {"cv", "const volatile"}, {"element", 10}},
            {{"id", 10}, {"kind", 0}, {"cv", "volatile"}},
            {{"id", 11}, {"kind", 5}, {"element", 12}},
            {{"id", 12}, {"kind", 0}, {"cppSpelling", "const int"}}
        })}};
    session.analyzer_materials.push_back({{"snapshot", session.snapshot},
        {"documents", session.documents}, {"report", std::move(report)}});
    return session;
}
void expect_fault(const Session& session, const Json& params, int code) {
    bool caught = false;
    try { (void)native_type_decomposition(session, params); }
    catch (const RpcFault& fault) { caught = fault.code == code; }
    assert(caught);
}
}
int main() {
    auto session = fixture();
    auto nested = native_type_decomposition(session, {{"typeId", 4}, {"snapshot", 17}});
    assert(nested.at("status") == "available");
    assert(nested.at("identityPath") == Json::array({4, 3, 2, 1}));
    assert(nested.at("topLevelCv").is_null());
    assert(nested.at("referenceKind") == "lvalue-reference");
    assert(nested.at("referencedTypeId") == 3);
    assert(nested.at("qualificationPath") == Json::array({
        {{"typeId", 4}, {"kind", "lvalue-reference"}, {"cv", nullptr}, {"declaredQualifiers", nullptr}},
        {{"typeId", 3}, {"kind", "pointer"}, {"cv", 2}, {"declaredQualifiers", "volatile"}},
        {{"typeId", 2}, {"kind", "array"}, {"cv", nullptr}, {"declaredQualifiers", nullptr}},
        {{"typeId", 1}, {"kind", "fundamental"}, {"cv", 1}, {"declaredQualifiers", "const"}}
    }));
    assert(nested.at("layers").at(0).at("kind") == "lvalue-reference");
    assert(nested.at("layers").at(1).at("kind") == "pointer");
    assert(nested.at("layers").at(1).at("cv") == 2);
    assert(nested.at("arrayDimensions").at(0).at("bound") == 4);
    assert(nested.at("underlyingRecord").at("cppSpelling") == "const int");
    assert(nested.at("underlyingRecord").at("cpp2Spelling") == "i32");
    assert(nested.at("compilerMaterial") == 0 && nested.at("snapshot") == 17);
    const auto member = native_type_decomposition(session, {{"typeId", 5}});
    assert(member.at("layers").at(0).at("ownerTypeId") == 6);
    assert(member.at("layers").at(0).at("ownerRecord").at("cppSpelling") == "Owned");
    assert(member.at("identityPath") == Json::array({5, 1}));
    assert(member.at("qualificationPath").at(1).at("declaredQualifiers") == "const");
    assert(!member.contains("referenceKind"));
    const auto dependent = native_type_decomposition(session, {{"typeId", 7}});
    assert(dependent.at("status") == "partial");
    assert(dependent.at("arrayDimensions").at(0).at("kind") == "dependent");
    assert(dependent.at("qualificationPath").size() == 2);
    const auto rref = native_type_decomposition(session, {{"typeId", 8}});
    assert(rref.at("status") == "available");
    assert(rref.at("referenceKind") == "rvalue-reference");
    assert(rref.at("referencedTypeId") == 9);
    assert(rref.at("topLevelCv") == "none");
    assert(rref.at("identityPath") == Json::array({8, 9, 10}));
    assert(rref.at("qualificationPath").at(0).at("declaredQualifiers") == "none");
    assert(rref.at("qualificationPath").at(1).at("declaredQualifiers") == "const volatile");
    assert(rref.at("qualificationPath").at(2).at("declaredQualifiers") == "volatile");
    const auto unavailable = native_type_decomposition(session, {{"typeId", 11}});
    assert(unavailable.at("qualificationPath").at(0).at("declaredQualifiers").is_null());
    assert(unavailable.at("qualificationPath").at(1).at("declaredQualifiers").is_null());
    expect_fault(session, {{"typeId", 4}, {"snapshot", 16}}, -32802);
    expect_fault(session, {{"typeId", 999}}, -32602);
    expect_fault(session, {{"typeId", 1}, {"compilerMaterial", 1}}, -32602);
    auto second = session.analyzer_materials.at(0);
    second["report"]["types"][0]["cppSpelling"] = "long";
    session.analyzer_materials.push_back(std::move(second));
    expect_fault(session, {{"typeId", 4}}, -32602);
    const auto selected = native_type_decomposition(session, {{"typeId", 4}, {"compilerMaterial", 1}});
    assert(selected.at("underlyingRecord").at("cppSpelling") == "long");
    session.documents.begin().value()["text"] = "int changed;\n";
    expect_fault(session, {{"typeId", 4}, {"compilerMaterial", 0}}, -32802);
    assert(nested.at("underlyingRecord").at("cppSpelling") == "const int");
}
