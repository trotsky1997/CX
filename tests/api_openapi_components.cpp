// SPDX-License-Identifier: Apache-2.0
#include <cx/api/openapi_components.hpp>
#include <cx/api/openapi_schema_refs.hpp>

#include <array>
#include <cassert>
#include <string>

using namespace cx::api;
using cx::json::array;
using cx::json::object;
using cx::json::value;

int main() {
    // Generate schemas through the actual cx model schema interface.
    auto text = openapi_model_component<std::string>("Text");
    auto numbers = openapi_model_component<std::vector<int>>("Numbers");
    std::array named{text, numbers, text};
    auto components = openapi_components(named);
    assert(components);
    auto& schemas = components->as<object>();
    assert(schemas.size() == 2);
    assert(cx::json::stringify(schemas.at("Text")) == cx::json::stringify(text.schema));

    // Model-style pointers, escaped property names and recursive references.
    value local(object{
        {"type", "object"},
        {"properties", object{
            {"a/b~c", object{{"type", "string"}}},
            {"copy", object{{"$ref", "#/properties/a~1b~0c"}}},
            {"parent", object{{"$ref", "#"}}}
        }},
        {"examples", array{object{{"$ref", "#/literal-data"}}}}
    });
    std::array local_inputs{OpenApiComponentSchema{"Node", local}};
    auto assembled = openapi_components(local_inputs);
    assert(assembled);
    auto& result = assembled->as<object>();
    assert(result.size() == 2);
    auto& node = result.at("Node").as<object>();
    auto& props = node.at("properties").as<object>();
    const auto copy_ref = props.at("copy").as<object>().at("$ref").as<std::string>();
    assert(copy_ref.starts_with("#/Node__"));
    assert(result.contains(copy_ref.substr(2)));
    assert(props.at("parent").as<object>().at("$ref").as<std::string>() == "#/Node");
    assert(node.at("examples").as<array>().at(0).as<object>().at("$ref").as<std::string>() == "#/literal-data");
    auto again = openapi_components(local_inputs);
    assert(again && cx::json::stringify(*again) == cx::json::stringify(*assembled));

    std::array conflict{text, OpenApiComponentSchema{"Text", value(object{{"type", "integer"}})}};
    auto rejected = openapi_components(conflict);
    assert(!rejected && rejected.error().name == "Text");
    std::array missing{OpenApiComponentSchema{"Broken", value(object{{"$ref", "#/missing"}})}};
    assert(!openapi_components(missing));
    std::array malformed{OpenApiComponentSchema{"Broken", value(object{{"$ref", "#/bad~2"}})}};
    assert(!openapi_components(malformed));

    // Exercise the real RouteSpec and document generator interfaces.
    std::array<RouteSpec, 1> routes{};
    OpenApiInfo info;
    info.title = "Component test";
    info.version = "1.0";
    auto document = openapi_document_with_components(routes, info, named);
    assert(document);
    auto& document_components = document->as<object>().at("components").as<object>();
    auto& document_schemas = document_components.at("schemas").as<object>();
    assert(document_schemas.contains("Text"));
    assert(document_schemas.contains("Numbers"));
}
