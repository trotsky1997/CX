// SPDX-License-Identifier: Apache-2.0
#include <cx/api/openapi_schema_refs.hpp>

#include <cassert>
#include <string>

namespace {
using cx::json::array;
using cx::json::object;
using cx::json::value;
using cx::api::openapi_schema_refs;
using cx::api::openapi_schema_ref_name;
using code = cx::api::OpenApiSchemaRefsErrorCode;

value document(object schemas, object paths = {}) {
    return object{{"components", object{{"schemas", std::move(schemas)}}},
                  {"paths", std::move(paths)}};
}

value ref(const char* name) {
    return object{{"$ref", name}};
}

void local_schema_projection() {
    auto input = document({
        {"Pet", object{{"type", "object"}, {"properties", object{
            {"name", object{{"type", "string"}}}}}}},
        {"Alias", ref("#/components/schemas/Pet")},
        {"List", object{{"type", "array"}, {"items", ref("#/components/schemas/Alias")}}}
    }, {{"/pets", object{{"schema", ref("#/components/schemas/List")}}}});
    auto report = openapi_schema_refs(input);
    assert(report);
    assert(report->schemas.size() == 3);
    const auto& list = report->schemas.at("List");
    assert(list.at("items").at("properties").at("name").at("type").string() == "string");
    assert(report->schemas.at("Alias").at("type").string() == "object");
    assert(report->usages.at("Pet").size() == 1);
    assert(report->usages.at("Pet")[0] == "#/components/schemas/Alias/$ref");
    assert(report->usages.at("Alias")[0] == "#/components/schemas/List/items/$ref");
    assert(report->usages.at("List")[0] == "#/paths/~1pets/schema/$ref");
    input = nullptr;
    assert(list.at("items").at("type").string() == "object");
}

void escaped_names_and_arrays() {
    auto name = openapi_schema_ref_name("#/components/schemas/A~1B~0C");
    assert(name && *name == "A/B~C");
    auto report = openapi_schema_refs(document({
        {"A/B~C", object{{"type", "integer"}}},
        {"Choice", object{{"anyOf", array{ref("#/components/schemas/A~1B~0C"), value(false)}}}}
    }));
    assert(report);
    assert(report->schemas.at("Choice").at("anyOf").at(std::size_t{0}).at("type").string() == "integer");
    assert(!report->schemas.at("Choice").at("anyOf").at(std::size_t{1}).as<bool>());
    assert(report->usages.at("A/B~C")[0] == "#/components/schemas/Choice/anyOf/0/$ref");
}

void missing_and_cyclic_references() {
    auto missing = openapi_schema_refs(document({{"A", ref("#/components/schemas/Missing")}}));
    assert(!missing && missing.error().code == code::missing_schema);
    assert(missing.error().reference == "#/components/schemas/Missing");
    auto cycle = openapi_schema_refs(document({
        {"A", ref("#/components/schemas/B")},
        {"B", object{{"properties", object{{"next", ref("#/components/schemas/A")}}}}}
    }));
    assert(!cycle && cycle.error().code == code::reference_cycle);
    auto self = openapi_schema_refs(document({{"A", ref("#/components/schemas/A")}}));
    assert(!self && self.error().code == code::reference_cycle);
    auto outside = openapi_schema_refs(document({}, {{"schema", ref("#/components/schemas/Absent")}}));
    assert(!outside && outside.error().code == code::missing_schema);
}

void malformed_references_and_budget() {
    for (const char* text : {"other.json#/components/schemas/A", "#/components/schemas/",
                             "#/components/schemas/A/B", "#/components/schemas/A~2", "#/components/schemas/A~"}) {
        auto result = openapi_schema_ref_name(text);
        assert(!result && result.error().code == code::malformed_reference);
    }
    auto bad = openapi_schema_refs(document({{"A", object{{"$ref", 42}}}}));
    assert(!bad && bad.error().code == code::malformed_reference);
    object chain;
    for (int i = 0; i < 150; ++i) {
        const auto name = "S" + std::to_string(i);
        const auto next = "#/components/schemas/S" + std::to_string(i + 1);
        chain.emplace(name, object{{"$ref", next}});
    }
    chain.emplace("S150", object{{"type", "string"}});
    auto limited = openapi_schema_refs(document(std::move(chain)));
    assert(!limited && limited.error().code == code::invalid_schema);
}
} // namespace

int main() {
    local_schema_projection();
    escaped_names_and_arrays();
    missing_and_cyclic_references();
    malformed_references_and_budget();
}
