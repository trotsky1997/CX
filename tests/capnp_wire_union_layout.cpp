// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_model.hpp>
#include <cassert>
#include <cstdint>
#include <limits>
#include <string>
#include <variant>

namespace cp = cx::model::capnp;
namespace binding = cp::binding_impl;

struct UnionRecord {
    std::uint16_t tag{}, other_tag{};
    std::uint32_t first{}, second{};
};

namespace {
template<class Schema> void accept(const Schema& schema) {
    cx::model::impl::state state{};
    assert(binding::check_schema(schema, state));
    assert(state.count == 0);
}
template<class Schema> void reject(const Schema& schema, const char* code, const char* field) {
    cx::model::impl::state state{};
    assert(!binding::check_schema(schema, state));
    assert(state.count > 0);
    bool matching = false;
    for (const auto& issue : state.failure.errors)
        if (issue.type == code && !issue.loc.empty())
            if (const auto* name = std::get_if<std::string>(&issue.loc[0]); name && *name == field)
                matching = true;
    assert(matching);
}
}

int main() {
    constexpr auto first = cx::model::field<&UnionRecord::first>("first");
    constexpr auto second = cx::model::field<&UnionRecord::second>("second");
    // Distinct tags can share the same scalar data slot.
    accept(cp::wire_schema({1,0},
        cp::union_case<&UnionRecord::tag>(0,0,cp::scalar_field(0,32,first)),
        cp::union_case<&UnionRecord::tag>(0,1,cp::scalar_field(1,32,second))));
    // Distinct slots do not make a duplicated discriminant case valid.
    reject(cp::wire_schema({2,0},
        cp::union_case<&UnionRecord::tag>(0,0,cp::scalar_field(0,32,first)),
        cp::union_case<&UnionRecord::tag>(0,0,cp::scalar_field(1,64,second))),
        "capnp_union","second");
    // Same wire selector location but a different C++ selector is unsupported.
    reject(cp::wire_schema({2,0},
        cp::union_case<&UnionRecord::tag>(0,0,cp::scalar_field(0,32,first)),
        cp::union_case<&UnionRecord::other_tag>(0,1,cp::scalar_field(1,64,second))),
        "capnp_union","second");
    // Same C++ selector at two different discriminant offsets is unsupported.
    reject(cp::wire_schema({2,0},
        cp::union_case<&UnionRecord::tag>(0,0,cp::scalar_field(0,32,first)),
        cp::union_case<&UnionRecord::tag>(16,1,cp::scalar_field(1,64,second))),
        "capnp_union","second");
    // An extreme unsigned slot must be invalid before any codec allocation.
    reject(cp::wire_schema({1,0},
        cp::union_case<&UnionRecord::tag>(0,0,cp::scalar_field(0,
            std::numeric_limits<std::uint64_t>::max(),first))),
        "capnp_layout","first");
}
