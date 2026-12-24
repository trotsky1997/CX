#include <cx/model/capnp_model_schema.hpp>
#include <cassert>
struct User {
    std::uint32_t number=0;
    std::string name;
    static constexpr auto cx_fields(){
        return std::tuple{cx::model::field<&User::number>("number"),cx::model::field<&User::name>("name")};
    }
};
int main(){
    using namespace cx::model::capnp::schema;
    auto described=describe_model_fields<User>({"User",0x8000000000000001ULL},
        field_options<&User::name>(1),field_model<&User::number>(0,Type{"UInt32",{}},{"id"}));
    assert(described.document && described.errors.empty());
    assert(described.document->declarations[0].fields[0].name=="number");
    assert(described.alias_to_field.at("id")=="number");
    auto bad=describe_model_fields<User>({"User",0x8000000000000001ULL});
    assert(!bad.document && bad.errors.size()==2);
}
