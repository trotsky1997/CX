// SPDX-License-Identifier: Apache-2.0
#include <cx/http/form_model.hpp>
#include <cassert>
#include <optional>
#include <string>
#include <vector>

struct FormFields {
    std::string name;
    std::vector<std::string> tags;
    std::optional<std::string> comment;
    std::optional<std::string> default_note="default";
    static constexpr auto cx_fields() {
        return cx::model::fields(
            cx::model::field<&FormFields::name>("name"),
            cx::model::field<&FormFields::tags>("tag"),
            cx::model::field<&FormFields::comment>("comment"),
            cx::model::field<&FormFields::default_note>("note").defaulted());
    }
};

int main() {
    using namespace cx::http;
    auto singleton=parse_form_model_utf8<FormFields>("name=one&tag=red");
    assert(singleton && singleton->tags==std::vector<std::string>{"red"});
    assert(!singleton->comment && singleton->default_note=="default");
    auto repeated=parse_form_model_utf8<FormFields>("name=two&tag=red&tag=blue&comment=present&note=override");
    assert(repeated && repeated->tags.size()==2 && repeated->comment=="present");
    assert(repeated->default_note=="override");
    auto required=parse_form_model_utf8<FormFields>("tag=red");
    assert(!required && required.error().kind()==FormModelErrorCode::validation);
    auto extra=parse_form_model_utf8<FormFields>("name=one&tag=red&extra=x");
    assert(!extra && extra.error().kind()==FormModelErrorCode::validation);
    auto raw=Form::parse_utf8("name=one&tag=red");
    assert(raw);
    auto untyped=form_to_json(*raw);
    assert(untyped && untyped->find("\"tag\":\"red\"")!=std::string::npos);
    FormModelOptions limited;
    limited.max_json_bytes=untyped->size();
    auto oversized=decode_form_model<FormFields>(*raw,limited);
    assert(!oversized && oversized.error().kind()==FormModelErrorCode::size_limit);
}
