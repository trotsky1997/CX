// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_protocol.hpp"

namespace cx::editor {
// Engaged empty suppresses weaker navigation when an explicitly selected
// stable declaration has no current bound target.
std::optional<Json> explicit_stable_declaration_locations(const Session&, const Json& params);
}
