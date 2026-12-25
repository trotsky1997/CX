// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cx/model/capnp_model_schema.hpp>
#include <cx/model/capnp_schema_layout.hpp>
#include <cassert>
#include <iostream>
#include <optional>
#include <string>

using namespace cx::model::capnp::schema;

struct PointerModel {
    std::optional<std::string> note;
    static constexpr auto cx_fields() { return std::tuple{cx::model::field<&PointerModel::note>("note")}; }
};
struct ScalarModel {
    std::optional<std::uint32_t> number;
    static constexpr auto cx_fields() { return std::tuple{cx::model::field<&ScalarModel::number>("number")}; }
};

int main() {
    constexpr std::uint64_t id=0xabcddcba12345678ULL;
    auto valid=describe_model_fields<PointerModel>({"PointerModel",id,OptionalPolicy::pointer_is_nullable},
        field_model<&PointerModel::note>(0,Type{"Text",{}}));
    assert(valid.document && valid.errors.empty());
    auto layout=layout_document(*valid.document);
    assert(layout && layout->structures[0].fields[0].storage==FieldStorage::pointer);
    auto disabled=describe_model_fields<PointerModel>({"PointerModel",id,OptionalPolicy::reject},
        field_model<&PointerModel::note>(0,Type{"Text",{}}));
    assert(!disabled.document && disabled.errors.size()==1 && disabled.errors[0].field=="note");
    assert(disabled.errors[0].error.message=="optional fields are disabled by the selected policy");
    auto scalar=describe_model_fields<ScalarModel>({"ScalarModel",id},
        field_model<&ScalarModel::number>(0,Type{"UInt32",{}}));
    assert(!scalar.document && scalar.errors.size()==1 && scalar.errors[0].field=="number");
    assert(scalar.errors[0].error.message=="optional scalar fields require an explicit presence field or union");
    auto pointer_override=describe_model_fields<ScalarModel>({"ScalarModel",id},
        field_model<&ScalarModel::number>(0,Type{"Text",{}}));
    assert(!pointer_override.document && pointer_override.errors[0].error.message==scalar.errors[0].error.message);
    auto scalar_override=describe_model_fields<PointerModel>({"PointerModel",id},
        field_model<&PointerModel::note>(0,Type{"UInt32",{}}));
    assert(!scalar_override.document && scalar_override.errors[0].field=="note");
    assert(scalar_override.errors[0].error.message=="optional fields cannot override to a scalar wire type without explicit presence");
    std::cout << "PASS Capnp typed descriptor optional policy applies to explicit wire overrides\n";
}
