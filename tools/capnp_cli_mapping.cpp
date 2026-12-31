// SPDX-License-Identifier: Apache-2.0
// Materialize one instantiation of the production projection per compilation.
// Import the corresponding owner directly to retain its precise input closure.
#include "capnp_cli_location.hpp"
#include <iostream>
#if defined(CX_MAP_INTERFACE)
#include <cx/model/capnp_interface.hpp>
using Location = cx::model::capnp::interface_model::Location;
constexpr auto owner = "cx::model::capnp::interface_model::Location";
#else
#include <cx/model/capnp_schema.hpp>
using Location = cx::model::capnp::schema::Location;
constexpr auto owner = "cx::model::capnp::schema::Location";
#endif

int main() {
    namespace projection = cx::capnp_cli_schema_projection;
    using Mapping = projection::location_detail::Map<Location>;
    using Json = projection::Json;
    static_assert(Mapping::count > 0);
    const Location sample{17, 19, 23};
    Json fields = Json::array();
    for (const auto& field : Mapping::fields) {
        fields.push_back(Json{{"member", field.field}, {"key", field.key},
                              {"type", "std::size_t"}, {"offset", field.offset},
                              {"width", sizeof(sample.*field.member)}});
    }
    const Json report{{"version", Mapping::version}, {"owner", owner},
                      {"size", sizeof(Location)}, {"alignment", alignof(Location)},
                      {"count", Mapping::count}, {"fields", fields},
                      {"projection", projection::location(sample)}};
    std::cout << report.dump() << '\n';
}
