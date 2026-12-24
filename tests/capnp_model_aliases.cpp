#include <cx/model/capnp_model_aliases.hpp>
#include <cassert>
struct Entry {
    std::string title;
    static constexpr auto cx_fields() { return std::tuple(cx::model::field<&Entry::title>("title")); }
};
int main() {
    namespace schema=cx::model::capnp::schema;
    auto title=schema::field_options<&Entry::title>(0);
    title.aliases={"name","label"};
    // Explicit document descriptor is the same owning representation returned
    // by describe_model_fields.
    schema::ModelDescription description;
    schema::Document document; document.file_id=0xabcdef0123456789ULL;
    schema::Declaration record; record.kind=schema::Kind::structure; record.name="Entry";
    schema::Field field; field.name="title"; field.ordinal=0; field.type={"Text",{}};
    record.fields.push_back(field); document.declarations.push_back(record);
    description.document=std::move(document); description.alias_to_field={{"name","title"},{"label","title"}};
    cx::json::value input(cx::json::object{{"name","sample"}});
    auto canonical=schema::apply_model_aliases(input,description);
    assert(canonical && canonical->as<cx::json::object>().at("title").as<std::string>()=="sample");
    auto encoded=schema::encode_model_with_aliases(input,description,"Entry");
    assert(encoded);
    cx::json::value conflict(cx::json::object{{"title","a"},{"label","b"}});
    assert(!schema::encode_model_with_aliases(conflict,description,"Entry"));
}
