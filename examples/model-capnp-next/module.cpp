// SPDX-License-Identifier: Apache-2.0
#include <cstdint>
#include <cstdio>
#include <string>
import cx.model.capnp.binding;
struct ModulePerson {
    std::uint64_t id=0;
    std::string name;
    static constexpr auto cx_capnp() {
        namespace cp=cx::model::capnp;
        return cp::wire_schema({1,1},
            cp::scalar_field(0,0,cx::model::field<&ModulePerson::id>("id")),
            cp::pointer_field(1,0,cx::model::field<&ModulePerson::name>("name").length(1,80)));
    }
};
int main() {
    auto encoded=cx::model::capnp::encode_model(ModulePerson{123,"Ada"});
    if (!encoded) return 1;
    auto decoded=cx::model::capnp::decode_model<ModulePerson>(encoded->bytes());
    if (!decoded) return 1;
    std::puts(decoded->name.c_str());
    return 0;
}
