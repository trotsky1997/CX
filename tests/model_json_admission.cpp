// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cassert>
using namespace cx::model;
struct Package {
    std::string name;
    static constexpr auto cx_fields() {return fields(field<&Package::name>("name"));}
};
int main() {
    options config{.extra_fields=extra::ignore,.max_items=3,.max_depth=2};
    const std::string source=R"({"name":"ok","extra":[{"secret":"never-echo"}]})";
    auto deep=validate_json<Package>(source,config); assert(!deep);
    auto const& d=deep.error().errors.at(0);
    assert(d.type=="recursion_limit" && d.offset==source.find("\"never-echo\""));
    assert((d.loc==location{std::string("extra"),std::size_t(0),std::string("secret")}));
    assert(deep.error().json().find("never-echo")==std::string::npos);
    config.max_depth=3; assert(validate_json<Package>(source,config));
    config.max_items=2;
    const std::string wide=R"({"name":"ok","extra":[0,1, 2]})";
    auto no=validate_json<Package>(wide,config); assert(!no);
    const auto& issue=no.error().errors.at(0);
    assert(issue.type=="collection_limit" && issue.offset==wide.rfind('2'));
    assert((issue.loc==location{std::string("extra")}));
    config.max_items=0; auto zero=cx::json::parse("[]",{0,0});assert(zero);
    auto first=cx::json::parse("[1]",{1,0});assert(!first && first.error().kind==cx::json::parse_error_kind::item_limit);
    auto none=validate_json<Package>("{}",{.max_errors=0});
    assert(!none && none.error().truncated && none.error().errors.empty());
    auto accepted=validate_json<Package>(R"({"name":"ok"})",{.max_errors=0});
    assert(accepted && accepted->name=="ok");
    auto invalid=cx::json::parse("[?]");assert(!invalid && invalid.error().kind==cx::json::parse_error_kind::syntax);
}
