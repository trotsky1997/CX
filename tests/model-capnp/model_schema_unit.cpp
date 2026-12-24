// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_model_schema.hpp>

#include <cassert>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace {
struct Child {
    std::string label;
};

struct Example {
    std::uint32_t count = 3;
    std::string title;
    std::vector<std::int16_t> samples;
    std::optional<std::string> note;

    static constexpr auto cx_fields() {
        return cx::model::impl::fields(
            cx::model::impl::field<&Example::count>("count"),
            cx::model::impl::field<&Example::title>("title"),
            cx::model::impl::field<&Example::samples>("samples"),
            cx::model::impl::field<&Example::note>("note"));
    }
};
}

// This source documents the intended API and can be wired into the project's
// existing test runner. It intentionally does not invoke a compiler or schema
// parser: the emitter is a separately supplied library implementation.
void model_capnp_schema_unit() {
    using namespace cx::model::capnp::schema;
    auto result = emit_model<Example>(
        {"Example", 0x9f4a7b6c2d1e3001ULL},
        field_options<&Example::count>(0, "3"),
        field_options<&Example::title>(1),
        field_options<&Example::samples>(2),
        field_options<&Example::note>(3));

    assert(result);
    assert(result->find("@0 :UInt32 = 3") != std::string::npos);
    assert(result->find("@1 :Text") != std::string::npos);
    assert(result->find("List(Int16)") != std::string::npos);

    auto scalar_optional = detail::type_of<std::optional<std::uint32_t>>(
        OptionalPolicy::pointer_is_nullable);
    assert(!scalar_optional);

    auto rejected_optional = detail::type_of<std::optional<std::string>>(
        OptionalPolicy::reject);
    assert(!rejected_optional);
}
