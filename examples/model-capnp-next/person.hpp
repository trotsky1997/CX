// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/model/capnp_model.hpp>
#include <cstdint>
#include <string>
#include <vector>
struct Person {
    std::uint64_t id=0;
    std::string name;
    std::vector<std::string> email;
    static constexpr auto cx_capnp() {
        namespace cp=cx::model::capnp;
        return cp::wire_schema({1,2},
            cp::scalar_field(0,0,cx::model::field<&Person::id>("id")),
            cp::pointer_field(1,0,cx::model::field<&Person::name>("name").length(1,80)),
            cp::pointer_field(2,1,cx::model::field<&Person::email>("email").length(0,8)));
    }
    static constexpr auto cx_fields() { return cx_capnp().model_fields(); }
};
