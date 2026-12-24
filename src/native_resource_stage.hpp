// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "native_resource_outputs.hpp"

namespace cx {

// Copy explicitly declared native resource outputs into the caller-owned app
// resource directory. The returned report records each source and destination.
// The destination is committed only after all declared files are staged.
Json stage_native_resources(const Plan &plan, const Path &app_resource_directory);

// Pure normal-project preparation. native.resourceStage opts a target app in;
// directory is a portable child path beside that app's executable (default
// "resources"). Missing products remain awaiting-linked-output for plan preview.
// Resources come from that app and its target dependency closure, never tools.
Json native_resource_stage_requests(const Plan &plan,
                                    const std::map<string, Path> &products = {});

// Called after the normal native linker has supplied actual products. Each
// application's managed directory is committed as one unit. On failure the
// thrown Failure carries the partial owning resourceStaging report as evidence.
Json stage_native_app_resources(const Plan &plan, const std::map<string, Path> &products);

} // namespace cx
