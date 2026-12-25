#include <cx/model.hpp>
#include <cx/model/capnp_model_schema.hpp>
#include <cassert>
#include <algorithm>
#include <iostream>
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
    assert(described.document->declarations[0].fields[0].ordinal == 0);
    assert(described.document->declarations[0].fields[1].ordinal == 1);
    assert(described.document->declarations[0].fields[1].name == "name");
    auto has_issue = [](const ModelDescription& report, std::string_view message) {
        return std::any_of(report.errors.begin(), report.errors.end(), [&](const auto& failure) {
            return failure.error.message.find(message) != std::string::npos;
        });
    };
    auto duplicate = describe_model_fields<User>({"User",0x8000000000000001ULL},
        field_options<&User::number>(0),field_options<&User::name>(0));
    assert(!duplicate.document && has_issue(duplicate,"duplicate Cap'n Proto field ordinal"));
    auto gap = describe_model_fields<User>({"User",0x8000000000000001ULL},
        field_options<&User::number>(0),field_options<&User::name>(2));
    assert(!gap.document && has_issue(gap,"contiguous Cap'n Proto sequence"));
    auto alias_collision = describe_model_fields<User>({"User",0x8000000000000001ULL},
        field_model<&User::number>(0,Type{"UInt32",{}},{"name"}),field_options<&User::name>(1));
    assert(!alias_collision.document && has_issue(alias_collision,"alias conflicts with a canonical field"));
    // Exercise the public direct model-to-IDL API, rather than only inspecting
    // descriptor AST. Reorder model fields explicitly, retain a scalar default.
    auto source=emit_model<User>({"User",0x8000000000000001ULL},
        field_options<&User::number>(1,"9"),field_options<&User::name>(0));
    assert(source);
    auto parsed=parse(*source);
    assert(parsed&&parsed->file_id==0x8000000000000001ULL);
    const auto& declaration=parsed->declarations.front();
    assert(declaration.name=="User"&&declaration.fields.size()==2);
    const auto& name=declaration.fields[0]; const auto& number=declaration.fields[1];
    assert(name.name=="name"&&name.ordinal==0&&name.type.name=="Text");
    assert(number.name=="number"&&number.ordinal==1&&number.type.name=="UInt32");
    assert(number.default_expression&&*number.default_expression=="9");
    auto rejected_source=emit_model<User>({"User",0x8000000000000001ULL},
        field_options<&User::number>(0),field_options<&User::name>(2));
    assert(!rejected_source&&rejected_source.error().message.find("contiguous")!=std::string::npos);
    std::cout<<"PASS direct model-to-IDL explicit ordinal workflow\n"
             <<"Observed emitted_bytes="<<source->size()<<" reparsed_fields="<<declaration.fields.size()
             <<" name_ordinal="<<name.ordinal<<" number_ordinal="<<number.ordinal
             <<" scalar_default="<<*number.default_expression<<" missing_errors="<<bad.errors.size()
             <<" rejected_source="<<!rejected_source<<"\n";
}
