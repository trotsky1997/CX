// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <algorithm>
#include <string>
#include <vector>

namespace cx::cli {
struct HelpOwnership {
    bool requested;
    bool discovery;
};
inline HelpOwnership help_ownership(const std::vector<std::string> &args,
                                    bool registered, bool output_only,
                                    bool version_request) {
    const auto end = std::find(args.begin(), args.end(), "--");
    const bool requested = std::find(args.begin(), end, "--help") != end ||
                           std::find(args.begin(), end, "-h") != end;
    // Root discovery has no command parser. Known commands must let their
    // own parser handle help, including preceding required value checks.
    return {requested,output_only || version_request || (requested && !registered)};
}
} // namespace cx::cli
