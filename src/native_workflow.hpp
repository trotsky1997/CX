// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include "migration_ir.hpp"
namespace cx {
struct GeneratedOutputStamp {
    string path;
    bool known = false, exists = false;
    std::int64_t mtime_ticks = 0;
};
// Ninja restat is an output timestamp observation, not a content comparison.
// Unknown observations conservatively remain changed.
Json generator_restat_report(const std::vector<GeneratedOutputStamp>& before,
                             const std::vector<GeneratedOutputStamp>& after);
Json generator_plan(const Path& root,const Json& specification);
Json run_generators(const Path& root,const Json& plan,const Options& options);
Json cmake_generated_actions(const migration::Graph&,const Json& commands);
Json ninja_generated_actions(const migration::Graph&,const Json& commands);
}
