// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/type_decomposition.hpp>
#include <cassert>

using namespace cx::analyzer;

int main() {
    const Json records = Json::array({
        {{"id", 1}, {"typeKindName", "builtin"}, {"cv", "const"}},
        {{"id", 2}, {"typeKindName", "pointer"}, {"cv", "const"}, {"element", 1}},
        {{"id", 3}, {"typeKindName", "array"}, {"cv", "none"}, {"element", 2},
         {"typeAttributes", {{"arrayBoundKind", "known"}, {"arrayBound", 4}}}},
        {{"id", 4}, {"typeKindName", "pointer"}, {"cv", "none"}, {"element", 5}},
        {{"id", 5}, {"typeKindName", "array"}, {"element", 1},
         {"typeAttributes", {{"arrayBoundKind", "known"}, {"arrayBound", 4}}}},
        {{"id", "owner"}, {"typeKindName", "record"}},
        {{"id", "member"}, {"typeKindName", "member-pointer"}, {"element", 1},
         {"owner", {{"typeId", "owner"}}}},
        {{"id", 6}, {"typeKindName", "lvalue-reference"}, {"element", 7}},
        {{"id", 7}, {"typeKindName", "rvalue-reference"}, {"element", 8}},
        {{"id", 8}, {"typeKindName", "block-pointer"}, {"element", 1}},
        {{"id", 9}, {"typeKindName", "array"}, {"element", 10},
         {"typeAttributes", {{"arrayBoundKind", "dependent"}, {"arrayBound", "N"}}}},
        {{"id", 10}, {"typeKindName", "array"}, {"element", 1},
         {"typeAttributes", {{"arrayBoundKind", "runtime"}, {"variablyModified", true}}}},
        {{"id", 11}, {"typeKindName", "array"}, {"element", 12},
         {"typeAttributes", {{"arrayBoundKind", "zero"}, {"arrayBound", 0}}}},
        {{"id", 12}, {"typeKindName", "array"}, {"element", 13},
         {"typeAttributes", {{"arrayBoundKind", "star"}}}},
        {{"id", 13}, {"typeKindName", "array"}, {"element", 1},
         {"typeAttributes", {{"arrayBoundKind", "unknown"}}}},
        {{"id", 14}, {"typeKindName", "vector"}, {"element", 1},
         {"typeAttributes", {{"vectorBoundKind", "known"}, {"vectorBound", 8}}}},
        {{"id", 15}, {"typeKindName", "pointer"}, {"element", 16}},
        {{"id", 16}, {"typeKindName", "pointer"}, {"element", 15}},
        {{"id", 17}, {"typeKindName", "pointer"}, {"element", "missing"}},
        {{"id", 18}, {"typeKindName", "pointer"}},
        {{"id", 19}, {"typeKindName", "member-pointer"}, {"element", 1}, {"owner", "absent"}},
        {{"id", 20}, {"typeKindName", "unrecognized"}, {"cppSpelling", "int *"}},
        {{"id", "1"}, {"typeKindName", "builtin"}}
    });

    const auto array = type_decomposition(3, records, false);
    assert(array.at("status") == "available");
    assert(array.at("topLevelCv") == "none");
    assert(array.at("identityPath") == Json::array({3, 2, 1}));
    assert(array.at("qualificationPath") == Json::array({
        {{"typeId", 3}, {"kind", "array"}, {"cv", "none"}, {"declaredQualifiers", "none"}},
        {{"typeId", 2}, {"kind", "pointer"}, {"cv", "const"}, {"declaredQualifiers", "const"}},
        {{"typeId", 1}, {"kind", "builtin"}, {"cv", "const"}, {"declaredQualifiers", "const"}}
    }));
    assert(array.at("layers").at(0).at("kind") == "array");
    assert(array.at("layers").at(1).at("kind") == "pointer");
    assert(array.at("layers").at(1).at("cv") == "const");
    assert(array.at("arrayDimensions").at(0).at("bound") == 4);
    assert(array.at("underlyingTypeId") == 1);
    assert(!array.contains("referenceKind"));

    const auto pointer = type_decomposition(4, {{"nodes", records}}, false);
    assert(pointer.at("status") == "available");
    assert(pointer.at("identityPath") == Json::array({4, 5, 1}));
    assert(pointer.at("qualificationPath").at(1).at("cv").is_null());
    assert(pointer.at("qualificationPath").at(1).at("declaredQualifiers").is_null());
    assert(pointer.at("layers").at(0).at("kind") == "pointer");
    assert(pointer.at("layers").at(1).at("kind") == "array");
    assert(pointer.at("underlyingRecord").at("cv") == "const");

    const auto member = type_decomposition("member", records, false);
    assert(member.at("status") == "available");
    assert(member.at("layers").at(0).at("ownerTypeId") == "owner");
    assert(member.at("layers").at(0).at("ownerRecord").at("id") == "owner");
    assert(member.at("identityPath") == Json::array({"member", 1}));
    assert(member.at("qualificationPath").at(0).at("declaredQualifiers").is_null());
    assert(type_decomposition(19, records, false).at("status") == "partial");

    const auto refs = type_decomposition(6, records, false);
    assert(refs.at("referenceKind") == "lvalue-reference");
    assert(refs.at("referencedTypeId") == 7);
    assert(refs.at("layers").at(0).at("kind") == "lvalue-reference");
    assert(refs.at("layers").at(1).at("kind") == "rvalue-reference");
    assert(refs.at("layers").at(2).at("kind") == "block-pointer");
    const auto rref = type_decomposition(7, records, false);
    assert(rref.at("referenceKind") == "rvalue-reference");
    assert(rref.at("referencedTypeId") == 8);

    const auto dependent = type_decomposition(9, records, false);
    assert(dependent.at("status") == "partial");
    assert(dependent.at("arrayDimensions").at(0).at("kind") == "dependent");
    assert(dependent.at("arrayDimensions").at(0).at("bound") == "N");
    assert(dependent.at("arrayDimensions").at(1).at("kind") == "runtime");
    assert(dependent.at("arrayDimensions").at(1).at("variablyModified") == true);
    const auto bounds = type_decomposition(11, records, false);
    assert(bounds.at("arrayDimensions").at(0).at("kind") == "zero");
    assert(bounds.at("arrayDimensions").at(0).at("bound") == 0);
    assert(bounds.at("arrayDimensions").at(1).at("kind") == "star");
    assert(bounds.at("arrayDimensions").at(2).at("kind") == "unknown");
    const auto vector = type_decomposition(14, records, false);
    assert(vector.at("status") == "available");
    assert(vector.at("vectorShapes").at(0).at("bound") == 8);

    const auto cycle = type_decomposition(15, records, false);
    assert(cycle.at("status") == "partial");
    assert(cycle.at("identityPath") == Json::array({15, 16}));
    assert(cycle.at("qualificationPath").size() == 2);
    assert(cycle.at("issues").at(0).at("reason") == "type-cycle");
    const auto missing = type_decomposition(17, records, true);
    assert(missing.at("status") == "partial");
    assert(missing.at("stoppedAt") == "missing");
    assert(missing.at("qualificationPath").size() == 1);
    assert(missing.at("issues").at(0).at("reason") == "type-record-outside-graph");
    assert(type_decomposition(18, records, false).at("issues").at(0).at("reason") == "missing-element-reference");
    const auto unknown = type_decomposition(20, records, false);
    assert(unknown.at("status") == "partial" && unknown.at("layers").empty());
    assert(unknown.at("qualificationPath").at(0).at("declaredQualifiers").is_null());
    assert(type_decomposition("1", records, false).at("underlyingTypeId") == "1");
    assert(type_decomposition(1, records, false).at("underlyingTypeId") == 1);

    const Json qualifiers = Json::array({
        {{"id", 21}, {"kind", 5}, {"cv", 3}, {"element", 22}},
        {{"id", 22}, {"kind", 5}, {"cv", 2}, {"element", 23}},
        {{"id", 23}, {"kind", 0}, {"cv", 0}},
        {{"id", 24}, {"kind", 0}, {"cv", 1}},
        {{"id", 25}, {"kind", 0}, {"cv", "volatile"}},
        {{"id", 26}, {"kind", 0}, {"cv", "const volatile"}},
        {{"id", 27}, {"kind", 0}, {"cppSpelling", "const int"}},
        {{"id", 28}, {"kind", 0}, {"cv", 4}},
        {{"id", 29}, {"kind", 0}, {"cv", false}},
        {{"id", 30}, {"kind", 0}, {"cv", "unavailable"}},
        {{"id", 31}, {"kind", 7}, {"element", {{"typeId", "absent"}}}},
        {{"id", 32}, {"kind", 6}}
    });
    const auto numeric = type_decomposition(21, qualifiers, false);
    assert(numeric.at("topLevelCv") == 3);
    assert(numeric.at("qualificationPath") == Json::array({
        {{"typeId", 21}, {"kind", "pointer"}, {"cv", 3}, {"declaredQualifiers", "const volatile"}},
        {{"typeId", 22}, {"kind", "pointer"}, {"cv", 2}, {"declaredQualifiers", "volatile"}},
        {{"typeId", 23}, {"kind", "fundamental"}, {"cv", 0}, {"declaredQualifiers", "none"}}
    }));
    assert(type_decomposition(24, qualifiers, false).at("qualificationPath").at(0).at("declaredQualifiers") == "const");
    assert(type_decomposition(25, qualifiers, false).at("qualificationPath").at(0).at("declaredQualifiers") == "volatile");
    assert(type_decomposition(26, qualifiers, false).at("qualificationPath").at(0).at("declaredQualifiers") == "const volatile");
    for (int id : {27, 28, 29, 30})
        assert(type_decomposition(id, qualifiers, false).at("qualificationPath").at(0).at("declaredQualifiers").is_null());
    const auto unresolved = type_decomposition(31, qualifiers, true);
    assert(unresolved.at("status") == "partial");
    assert(unresolved.at("referenceKind") == "rvalue-reference");
    assert(unresolved.at("referencedTypeId") == "absent");
    assert(unresolved.at("identityPath") == Json::array({31}));
    assert(unresolved.at("qualificationPath").size() == 1);
    assert(unresolved.at("issues").at(0).at("reason") == "type-record-outside-graph");
    const auto no_element = type_decomposition(32, qualifiers, false);
    assert(no_element.at("referencedTypeId").is_null());
    assert(no_element.at("issues").at(0).at("reason") == "missing-element-reference");
}
