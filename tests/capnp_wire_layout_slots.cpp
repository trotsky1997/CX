// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_model.hpp>
#include <cassert>
#include <cstdint>
#include <string>
namespace cp = cx::model::capnp;
namespace binding = cp::binding_impl;
struct Example { std::uint32_t first{},second{}; std::string text; };
int main() {
    constexpr auto a = cx::model::field<&Example::first>("first");
    constexpr auto b = cx::model::field<&Example::second>("second");
    constexpr auto t = cx::model::field<&Example::text>("text");
    const auto check = [](const auto& schema, bool valid, const char* code) {
        cx::model::impl::state state{};
        assert(binding::check_schema(schema,state) == valid);
        if (valid) assert(state.count == 0);
        else {
            assert(state.count > 0);
            bool found=false;
            for (const auto& item : state.failure.errors) found |= item.type == code;
            assert(found);
        }
    };
    check(cp::wire_schema({1,1},cp::scalar_field(0,0,a),cp::scalar_field(1,32,b),cp::pointer_field(2,0,t)),true,"");
    check(cp::wire_schema({1,1},cp::scalar_field(0,0,a),cp::scalar_field(0,32,b)),false,"capnp_ordinal");
    check(cp::wire_schema({1,1},cp::scalar_field(0,0,a),cp::scalar_field(1,0,b)),false,"capnp_layout");
    check(cp::wire_schema({1,1},cp::scalar_field(0,64,a)),false,"capnp_layout");
    check(cp::wire_schema({1,1},cp::pointer_field(0,1,t)),false,"capnp_layout");
}
