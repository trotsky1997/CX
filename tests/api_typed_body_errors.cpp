// SPDX-License-Identifier: Apache-2.0
#include <cx/api/typed.hpp>

#include <cassert>
#include <string>

namespace {

struct PathError {
    std::string path;
    std::string code;
    std::string message;
};

struct MessageError {
    std::string message;
};

void test_field_error_projection() {
    const auto field = cx::api::typed_detail::field_error(
        PathError{"/profile/name", "required", "Name is required"});
    assert(field.path == "/profile/name");
    assert(field.code == "required");
    assert(field.message == "Name is required");
}

void test_error_without_path_or_code() {
    const auto field = cx::api::typed_detail::field_error(MessageError{"Invalid value"});
    assert(field.path.empty());
    assert(field.code == "validation");
    assert(field.message == "Invalid value");
}

struct NativeFields {
    int number{};
    std::string name;
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&NativeFields::number>("number"),
                                  cx::model::field<&NativeFields::name>("name"));
    }
};

void test_actual_model_validation() {
    auto invalid=cx::model::validate_json<NativeFields>(R"({"number":"x","name":17})");
    assert(!invalid && invalid.error().errors.size()==2);
    auto response=cx::api::typed_detail::input_error(cx::http::JsonError::validation_failure(invalid.error()));
    const std::string body(reinterpret_cast<const char*>(response.body.data()),response.body.size());
    assert(response.status==422);
    assert(body.find("body.number")!=std::string::npos);
    assert(body.find("body.name")!=std::string::npos);
    auto malformed=cx::model::validate_json<NativeFields>("{");
    assert(!malformed);
    response=cx::api::typed_detail::input_error(cx::http::JsonError::validation_failure(malformed.error()));
    assert(response.status==400);
}
} // namespace

int main() {
    test_field_error_projection();
    test_error_without_path_or_code();
    test_actual_model_validation();
}
