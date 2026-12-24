// SPDX-License-Identifier: Apache-2.0
// Model-backed configuration API checks that do not depend on filesystem
// fixture construction.
#include <cx/config.hpp>

#include <cassert>
#include <cstddef>
#include <string_view>

namespace {

struct ServiceConfig {
    std::string_view name;
    int port = 0;

    static constexpr auto cx_fields() {
        return cx::model::fields(
            cx::model::field<&ServiceConfig::name>("name"),
            cx::model::field<&ServiceConfig::port>("port"));
    }
};

bool valid_values_decode() {
    auto parsed = cx::model::validate_json<ServiceConfig>(
        R"({"name":"gateway","port":8443})");
    // The fixture model uses owning-compatible standard fields in production;
    // this test's string_view is used only to make the expected values clear.
    return parsed && parsed->name == "gateway" && parsed->port == 8443;
}

bool invalid_input_preserves_validation_failure() {
    auto parsed = cx::model::validate_json<ServiceConfig>(
        R"({"name":7,"port":"wrong"})");
    if (parsed) return false;

    auto error = cx::ConfigLoadError::validation_failure(std::move(parsed.error()));
    return error.kind() == cx::ConfigLoadErrorCode::validation_error &&
           error.operation_id() == cx::ConfigLoadOperation::validate_json &&
           error.domain() == "cx.config" &&
           error.code() == "cx.config.load_validation_failed" &&
           error.operation() == "model::validate_json" &&
           error.validation_error() != nullptr && error.content_error() == nullptr;
}

bool missing_input_preserves_validation_failure() {
    auto parsed = cx::model::validate_json<ServiceConfig>(R"({})");
    if (parsed) return false;

    auto error = cx::ConfigLoadError::validation_failure(std::move(parsed.error()));
    return error.validation_error() != nullptr &&
           error.kind() == cx::ConfigLoadErrorCode::validation_error;
}

} // namespace

int main() {
    assert(valid_values_decode());
    assert(invalid_input_preserves_validation_failure());
    assert(missing_input_preserves_validation_failure());
    return 0;
}
