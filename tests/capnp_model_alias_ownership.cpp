// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_model_aliases.hpp>
#include <cassert>

namespace schema = cx::model::capnp::schema;
namespace dynamic = cx::model::capnp::dynamic;

int main() {
    schema::ModelDescription description;
    schema::Document doc;
    doc.file_id = 0xabcdef0123456789ULL;
    schema::Declaration record;
    record.kind = schema::Kind::structure;
    record.name = "Record";
    schema::Field field;
    field.name = "title";
    field.ordinal = 0;
    field.type = {"Text", {}};
    record.fields.push_back(field);
    doc.declarations.push_back(record);
    description.document = std::move(doc);
    description.alias_to_field = {{"name", "title"}, {"label", "title"}};

    auto source = cx::json::parse(R"({"name":"owned","other":{"count":7}})");
    assert(source);
    auto canonical = schema::apply_model_aliases(*source, description);
    assert(canonical && source->as<cx::json::object>().contains("name"));
    assert(canonical->at("title").string() == "owned");
    assert(!canonical->as<cx::json::object>().contains("name"));
    source->as<cx::json::object>().clear();
    description.alias_to_field.clear();
    assert(canonical->at("title").string() == "owned");
    assert(canonical->at("other").at("count").integer() == 7);

    description.alias_to_field = {{"name", "title"}, {"label", "title"}};
    auto collision = cx::json::parse(R"({"name":"a","label":"b"})");
    assert(collision);
    auto rejected = schema::apply_model_aliases(*collision, description);
    assert(!rejected && rejected.error().code == dynamic::ErrorCode::duplicate_field);
    assert(rejected.error().path == "$[\"title\"]");
    auto scalar = schema::apply_model_aliases(cx::json::value(7), description);
    assert(!scalar && scalar.error().code == dynamic::ErrorCode::type_mismatch);
    description.document.reset();
    auto incomplete = schema::apply_model_aliases(*collision, description);
    assert(!incomplete && incomplete.error().code == dynamic::ErrorCode::invalid_layout);
}
