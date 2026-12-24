// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "editor_protocol.hpp"

namespace cx::editor {
// Project compiler identifier ranges through explicit one-based cppfront
// physical line pairs and current source buffers.
void project_cpp2_line_maps(Json& facts, const Json& documents, const Json& maps);
}
