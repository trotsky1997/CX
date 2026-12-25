// SPDX-License-Identifier: Apache-2.0
#include <cx/api/openapi_operation_lookup.hpp>
#include <cassert>

using namespace cx::api;
using cx::json::object;
using cx::json::value;

int main() {
    using Code = OpenApiOperationLookupErrorCode;
    const object operation{{"operationId", "readItem"}};
    const object valid_item{{"get", operation}, {"x-GET", "extension"}, {"summary", "details"}};
    const auto make_document = [](object item) -> value {
        return object{{"paths", object{{"/items/{id}", std::move(item)}}}};
    };
    const auto valid = OpenApiOperationLookup::from_document(make_document(valid_item));
    assert(valid);
    auto lookup = valid->by_path_method("/items/{id}", "gEt");
    assert(lookup && lookup->operation_id == "readItem" && lookup->method == "get");
    assert(lookup->path_item_metadata.as<object>().contains("x-GET"));
    assert(lookup->path_item_metadata.as<object>().contains("summary"));
    assert(!lookup->path_item_metadata.as<object>().contains("get"));
    assert(!valid->by_path_method("/items/42", "GET"));
    for (const auto& name : {"GET", "gEt", "Post", "TRACE"}) {
        auto invalid = OpenApiOperationLookup::from_document(make_document(object{{name, operation}}));
        assert(!invalid && invalid.error().code == Code::invalid_document);
    }
    auto duplicate_case = valid_item;
    duplicate_case.emplace("GET", object{{"operationId", "differentId"}});
    auto invalid = OpenApiOperationLookup::from_document(make_document(std::move(duplicate_case)));
    assert(!invalid && invalid.error().code == Code::invalid_document);
}
