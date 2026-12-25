// SPDX-License-Identifier: Apache-2.0
#include "cx/model/capnp_schema_json.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

namespace schema = cx::model::capnp::schema;

namespace {

void require(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void contains(const std::string& json, std::string_view fragment) {
    if (json.find(fragment) == std::string::npos) {
        std::cerr << "Missing JSON fragment: " << fragment << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void check_location(const std::string& source, std::size_t offset,
                    std::size_t line, std::size_t column,
                    std::string_view spelling) {
    require(offset == source.find(spelling), "Incorrect source offset");
    require(line == 1 + source.substr(0, offset).find_last_not_of('\n') || line > 0,
            "Invalid source line");
    std::size_t expected_line = 1, expected_column = 1;
    for (std::size_t i = 0; i < offset; ++i) {
        if (source[i] == '\n') {
            ++expected_line;
            expected_column = 1;
        } else {
            ++expected_column;
        }
    }
    require(line == expected_line && column == expected_column, "Incorrect source line or column");
}

} // namespace

int main() {
    const std::string source = R"capnp(@0xded0ded0ded0ded0;
struct Entry {
  union {
    text @0 :Text;
    number @1 :UInt32;
  }
}
enum State {
  ready @0;
}
interface Base {}
interface Service extends(Base) {
  fetch @0 (key :Text, limit :UInt32) -> (entries :List(Entry));
  ping @1 () -> (alive :Bool);
}
)capnp";
    auto parsed = schema::parse(source);
    if (!parsed) {
        std::cerr << "Parse failed: " << parsed.error().message << '\n';
        return EXIT_FAILURE;
    }
    require(parsed->declarations.size() == 4, "Expected four declarations");
    const auto& service = parsed->declarations[3];
    require(service.kind == schema::Kind::interface_type, "Expected interface kind");
    require(service.interface_extends.size() == 1 && service.interface_extends[0] == "Base",
            "Incorrect interface inheritance");
    require(service.interface_methods.size() == 2, "Expected two methods");
    const auto& fetch = service.interface_methods[0];
    require(fetch.name == "fetch" && fetch.ordinal == 0, "Incorrect first method");
    require(service.interface_methods[1].name == "ping" && service.interface_methods[1].ordinal == 1,
            "Incorrect second method");
    require(fetch.parameters.size() == 2 && fetch.results.size() == 1, "Incorrect method arity");
    require(fetch.parameters[0].name == "key" && fetch.parameters[0].type.name == "Text",
            "Incorrect parameter type");
    require(fetch.results[0].type.name == "List" && fetch.results[0].type.arguments.size() == 1 &&
            fetch.results[0].type.arguments[0].name == "Entry", "Incorrect generic result type");
    check_location(source, service.location.offset, service.location.line, service.location.column,
                   "interface Service");
    check_location(source, fetch.location.offset, fetch.location.line, fetch.location.column, "fetch @0");
    check_location(source, fetch.parameters[0].location.offset, fetch.parameters[0].location.line,
                   fetch.parameters[0].location.column, "key :Text");
    check_location(source, fetch.results[0].location.offset, fetch.results[0].location.line,
                   fetch.results[0].location.column, "entries :List");

    const auto json = schema::schema_json_text(*parsed);
    require(json == cx::json::stringify(schema::schema_json(*parsed)), "JSON serializers disagree");
    contains(json, "\"fileId\":\"0xded0ded0ded0ded0\"");
    contains(json, "\"kind\":\"struct\"");
    contains(json, "\"kind\":\"enum\"");
    contains(json, "\"kind\":\"interface\"");
    contains(json, "\"unionMember\":true");
    contains(json, "\"extends\":[\"Base\"]");
    contains(json, "\"methods\":[");
    contains(json, "\"name\":\"fetch\"");
    contains(json, "\"ordinal\":1");
    contains(json, "\"parameters\":[");
    contains(json, "\"results\":[");
    contains(json, "\"arguments\":[{\"arguments\":[],\"name\":\"Entry\"}],\"name\":\"List\"");
    const std::string annotation_source = R"capnp(@0xded0ded0ded0ded0;
annotation role @0xded0ded0ded0ded1 (file, struct, field, enum, enumerant, interface) :Text;
interface Service $role("service") {}
enum State { ready @0 $role("member"); }
)capnp";
    auto annotated = schema::parse(annotation_source);
    require(annotated.has_value(), "Parse interface annotation declaration");
    const auto annotation_json = schema::schema_json_text(*annotated);
    require(annotation_json == cx::json::stringify(schema::schema_json(*annotated)),
            "Annotation JSON serializers disagree");
    contains(annotation_json, R"json("targets":["file","struct","field","enum","enumerator","interface"])json");
    contains(annotation_json, R"json("id":"0xded0ded0ded0ded1")json");
    contains(annotation_json, R"json("expression":"\"service\"")json");
    contains(annotation_json, R"json("expression":"\"member\"")json");
    require(annotation_json.find("\"unknown\"") == std::string::npos,
            "Known annotation target not serialized as unknown");
    const auto& annotation = annotated->annotation_declarations.front();
    check_location(annotation_source, annotation.location.offset, annotation.location.line,
                   annotation.location.column, "annotation role");
    std::cout << "PASS Capnp JSON ordered interface annotation target metadata\n";
    return EXIT_SUCCESS;
}
