// SPDX-License-Identifier: Apache-2.0
#include <cx/api/openapi_operation_lookup.hpp>
#include <cassert>
#include <iostream>
using namespace cx::api;
using cx::json::object;
using cx::json::value;
int main() {
    auto summaries = [] {
        value doc = object{{"paths", object{
            {"/z", object{{"get", object{{"operationId","alpha"}}},
                          {"post", object{{"operationId","middle"}}},
                          {"summary", "Not an operation"}}},
            {"/a", object{{"get", object{{"operationId","zeta"}}}}},
            {"x-info", object{}}
        }}};
        auto lookup = OpenApiOperationLookup::from_document(doc);
        assert(lookup);
        auto list = lookup->operations();
        assert(list.size() == 3);
        assert(list[0].operation_id == "alpha" && list[0].path == "/z" && list[0].method == "get");
        assert(list[1].operation_id == "middle" && list[1].method == "post");
        assert(list[2].operation_id == "zeta" && list[2].path == "/a");
        auto actual = lookup->by_operation_id(list[1].operation_id);
        assert(actual && actual->path == list[1].path && actual->method == list[1].method);
        doc = object{};
        return list;
    }();
    assert(summaries[0].operation_id == "alpha" && summaries[2].path == "/a");
    auto empty = OpenApiOperationLookup::from_document(object{{"paths",object{}}});
    assert(empty && empty->operations().empty());
    auto duplicate = OpenApiOperationLookup::from_document(object{{"paths",object{
        {"/one",object{{"get",object{{"operationId","same"}}}}},
        {"/two",object{{"get",object{{"operationId","same"}}}}}
    }}});
    assert(!duplicate && duplicate.error().code == OpenApiOperationLookupErrorCode::duplicate_operation_id);
    std::cout << "PASS OpenAPI operation summary enumeration identity, order and ownership\n";
}
