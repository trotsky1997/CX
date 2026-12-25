// SPDX-License-Identifier: Apache-2.0
#include <cx/http/form_model.hpp>
#include <cassert>
#include <optional>
#include <string>
#include <vector>
#include <iostream>
#include <variant>
#include <algorithm>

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

struct NullableArrays {
    std::optional<std::vector<std::string>> optional_tags;
    std::vector<std::optional<std::string>> values;
    std::string name;
    static constexpr auto cx_fields() {
        return cx::model::fields(
            cx::model::field<&NullableArrays::optional_tags>("optional"),
            cx::model::field<&NullableArrays::values>("value"),
            cx::model::field<&NullableArrays::name>("name"));
    }
};

static void projection_and_error_trace() {
    using namespace cx::http;
    auto single=parse_form_model_utf8<NullableArrays>("name=one&optional=red&value");
    assert(single && single->optional_tags &&
           *single->optional_tags==std::vector<std::string>{"red"});
    assert(single->values.size()==1 && !single->values[0]);
    auto absent=parse_form_model_utf8<NullableArrays>("name=two&value=hello+world&value");
    assert(absent && !absent->optional_tags && absent->values.size()==2);
    assert(absent->values[0]=="hello world" && !absent->values[1]);
    auto null_array=parse_form_model_utf8<NullableArrays>("name=three&optional&value=");
    assert(null_array && !null_array->optional_tags && null_array->values.size()==1 &&
           null_array->values[0]=="");

    auto raw=Form::parse_utf8("tag&extra=x");
    assert(raw);
    auto invalid=decode_form_model<FormFields>(*raw);
    assert(!invalid && invalid.error().kind()==FormModelErrorCode::validation);
    assert(invalid.error().operation_id()==FormModelOperation::validate_json);
    const auto* error=invalid.error().validation_error();
    assert(error && error->errors.size()==3 && !error->truncated);
    bool missing=false, null_element=false, extra=false;
    for(const auto& issue:error->errors) {
        if(issue.loc.empty()) continue;
        const auto* name=std::get_if<std::string>(&issue.loc[0]);
        if(!name) continue;
        missing |= *name=="name" && issue.type=="missing";
        extra |= *name=="extra" && issue.type=="extra_forbidden";
        null_element |= *name=="tag" && issue.loc.size()==2 &&
          std::holds_alternative<std::size_t>(issue.loc[1]) &&
          std::get<std::size_t>(issue.loc[1])==0;
    }
    assert(missing && null_element && extra);
    FormModelOptions limited;
    limited.model.max_errors=2;
    auto truncated=decode_form_model<FormFields>(*raw,limited);
    assert(!truncated && truncated.error().validation_error());
    auto* capped=truncated.error().validation_error();
    assert(capped->errors.size()==2 && capped->truncated);
    std::cout << "TRACE form_projection singleton_array=" << single->optional_tags->size()
              << " absent_optional=" << !absent->optional_tags << " repeated_values=" << absent->values.size()
              << " null_array=" << !null_array->optional_tags << " errors=" << error->errors.size()
              << " missing=" << missing << " array_index=" << null_element << " extra=" << extra
              << " capped=" << capped->errors.size() << " truncated=" << capped->truncated << '\n';
}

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
    projection_and_error_trace();
}
