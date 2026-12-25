#include "cx/model/capnp_schema.hpp"
#include "cx/model/capnp_schema_codegen.hpp"

#include <cassert>
#include <fstream>
#include <iostream>
#include <string_view>

using namespace cx::model::capnp::schema;

int main(int argc, char** argv) {
    assert(argc==1 || argc==2);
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
    document.declarations.push_back(record);
    auto generated = generate_cpp(document, "demo::model");
    assert(generated);
    assert(generated->find("namespace demo") != std::string::npos);
    assert(generated->find("enum class Color") != std::string::npos);
    assert(generated->find("std::uint32_t count{}") != std::string::npos);
    assert(generated->find("std::string label{}") != std::string::npos);
    assert(generated->find("std::vector<Color> colors{}") != std::string::npos);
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
    auto model = parse(R"capnp(@0xabcdef1234567890;
enum Shade { red @0; blue @1; }
struct Child { value @0 :UInt32; }
struct Parent {
    shades @0 :List(Shade);
    groups @1 :List(List(Child));
}
)capnp");
    assert(model);
    auto source = generate_cpp(*model, "example");
    assert(source && source->find("std::vector<Shade> shades{}") != std::string::npos &&
           source->find("std::vector<std::vector<Child>> groups{}") != std::string::npos);
    std::size_t diagnostics = 0;
    for (auto text : {
        "@0xabcdef1234567890; struct Parent { items @0 :List(Missing); }",
        "@0xabcdef1234567890; struct Parent { items @0 :List(List(Missing)); }",
        "@0xabcdef1234567890; struct Parent { item @0 :Child; } struct Child { value @0 :UInt32; }"}) {
        auto input = parse(text);
        assert(input);
        auto failed = generate_cpp(*input, "example");
        assert(!failed && failed.error().message.find("unsupported or unresolved field type") != std::string::npos);
        ++diagnostics;
    }
    if (argc==2) { std::ofstream out(argv[1]); out << *source; out.close(); assert(out); }
    std::cout << "named_list_header_bytes=" << source->size()
              << " named_enum_lists=1 nested_struct_lists=1 diagnostics=" << diagnostics << '\n';
    return 0;
}
