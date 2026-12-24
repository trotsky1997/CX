// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cx.hpp"

namespace cx {

// Describe explicitly declared resources attached to native Plan nodes.
// Each node's native.resourceOutputs is an array of objects with package,
// resource, kind and path strings, and an optional generator node id.
// A relative path is relative to the consumer's source directory. Paths are
// normalized lexically; this operation does not inspect the filesystem.
// Invalid declarations throw internal::Failure with code native-resource-output.
Json native_resource_outputs(const Plan &plan);

} // namespace cx
