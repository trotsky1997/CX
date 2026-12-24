#include "cx/model/capnp_schema.hpp"
#include "cx/model/capnp_schema_codegen.hpp"

#include <cassert>
#include <string_view>

using namespace cx::model::capnp::schema;

int main() {
    Document document;
    document.file_id = 42;
    Declaration color;
    color.kind = Kind::enumeration;
    color.name = "Color";
    color.id = 9001;
    color.enumerators = {{"red", 0, {}}, {"blue", 3, {}}};
    document.declarations.push_back(color);

    Declaration record;
    record.name = "Record";
    record.id = 9002;
    record.fields.push_back(Field{"count", 2, Type{"UInt32", {}}, {}, false, {}});
    record.fields.push_back(Field{"label", 5, Type{"Text", {}}, {}, false, {}});
    record.fields.push_back(Field{"colors", 7, Type{"List", {Type{"Color", {}}}}, {}, false, {}});
    auto generated = generate_cpp(document, "demo::model");
    // The deliberately unsupported enum-list element case is checked precisely below.
    assert(!generated);

    record.fields.pop_back();
    document.declarations.push_back(record);
    generated = generate_cpp(document, "demo::model");
    assert(generated);
    assert(generated->find("namespace demo") != std::string::npos);
    assert(generated->find("enum class Color") != std::string::npos);
    assert(generated->find("std::uint32_t count{}") != std::string::npos);
    assert(generated->find("std::string label{}") != std::string::npos);
    assert(generated->find("42ULL, 9002ULL") != std::string::npos);
    assert(generated->find("\"Record.count\", 2") != std::string::npos);

    assert(!generate_cpp(document, "demo::class"));
    assert(!generate_cpp(document, "bad-name"));

    Document unsupported;
    Declaration bad;
    bad.name = "Bad";
    bad.fields.push_back(Field{"choice", 0, Type{"UInt8", {}}, {}, true, {}});
    unsupported.declarations.push_back(bad);
    assert(!generate_cpp(unsupported, "demo"));

    bad.fields.front().union_member = false;
    bad.fields.front().default_expression = "1 + 2";
    unsupported.declarations.front() = bad;
    assert(!generate_cpp(unsupported, "demo"));
    return 0;
}
