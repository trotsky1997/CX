#include "cx/model/capnp_schema_emit.hpp"

#include <cassert>
#include <expected>
#include <string>

using namespace cx::model::capnp::schema;

namespace {

Document sample_document() {
    Document document;
    document.file_id = 0xabc123;
    document.imports.push_back(Import{"dep", "path/with \"quote\"\\tail.capnp", {}});

    Declaration root;
    root.kind = Kind::structure;
    root.name = "Root";
    root.id = 0xabc124;
    root.fields.push_back(Field{"count", 7, Type{"UInt32", {}}, std::string{"42"}, false, {}});
    root.fields.push_back(Field{"choiceText", 2, Type{"Text", {}}, std::nullopt, true, {}});
    root.fields.push_back(Field{"choiceNumber", 9, Type{"Int64", {}}, std::nullopt, true, {}});
    root.fields.push_back(Field{"children", 12, Type{"List", {Type{"dep.Child", {}}}}, std::nullopt, false, {}});

    Declaration nested;
    nested.kind = Kind::enumeration;
    nested.name = "State";
    nested.enumerators.push_back(Enumerator{"ready", 3, {}});
    nested.enumerators.push_back(Enumerator{"done", 8, {}});
    root.nested.push_back(nested);
    document.declarations.push_back(root);

    Declaration top_enum;
    top_enum.kind = Kind::enumeration;
    top_enum.name = "Mode";
    top_enum.enumerators.push_back(Enumerator{"fast", 1, {}});
    document.declarations.push_back(top_enum);
    return document;
}

} // namespace

int main() {
    const auto document = sample_document();
    const auto first = emit(document);
    assert(first);
    const auto second = emit(document);
    assert(second && *first == *second);

    const auto reparsed = parse(*first);
    assert(reparsed);
    assert(reparsed->file_id == document.file_id);
    assert(reparsed->declarations.size() == document.declarations.size());
    const auto& root = reparsed->declarations.front();
    assert(root.name == "Root" && root.id == document.declarations.front().id);
    assert(root.fields.size() == 4);
    assert(root.fields[0].name == "count" && root.fields[0].ordinal == 7);
    assert(root.fields[1].union_member && root.fields[2].union_member);
    assert(root.fields[3].type.name == "List");
    assert(root.nested.size() == 1 && root.nested[0].enumerators.size() == 2);
    assert(reparsed->imports.size() == 1);
    assert(reparsed->imports[0].path == document.imports[0].path);

    auto invalid = document;
    invalid.file_id = 0;
    assert(!emit(invalid));
    invalid = document;
    invalid.declarations[0].name = "bad-name";
    assert(!emit(invalid));
    invalid = document;
    invalid.declarations[0].fields[1].ordinal = invalid.declarations[0].fields[0].ordinal;
    assert(!emit(invalid));
    invalid = document;
    invalid.declarations[0].fields[0].default_expression = "42;\nstruct Broken";
    assert(!emit(invalid));

    invalid = document;
    invalid.declarations[0].fields[0].default_expression = std::string{"\"line\\nquote\\\"\""};
    const auto escaped_default = emit(invalid);
    assert(escaped_default);
    assert(parse(*escaped_default));
}
