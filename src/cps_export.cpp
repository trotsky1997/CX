// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

namespace cx::cps {
Result<Json> export_package(const Json& description) {
    if(!description.is_object())return std::unexpected(Error{"cps-export","package export requires object",{}});
    // Canonical unconstrained export is metadata only; validate exactly the
    // same model as parse without inventing a descriptor installation path.
    Json output=description;
    if(!output.contains("cps_version"))output["cps_version"]="0.15";
    auto validated=validate_package_document(output);
    if(!validated)return std::unexpected(validated.error());
    return output;
}
} // namespace cx::cps
