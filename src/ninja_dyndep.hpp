// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "ninja_frontend.hpp"

namespace cx::migration::ninja {

struct DyndepPath {
    string name;
    Location at;
};

struct DyndepRecord {
    Location at;
    DyndepPath output;
    std::vector<DyndepPath> implicit_outputs, implicit_inputs;
    bool restat = false;
    std::optional<Location> restat_at;
};

struct DyndepFile {
    Location version_at;
    std::vector<DyndepRecord> records;
};

// Parses supplied bytes only. All strings and locations are owned by the result.
DyndepFile parse_dyndep(std::string_view text, const string &filename);

struct BoundDyndep {
    std::shared_ptr<const Edge> edge;
    DyndepRecord record;
};

// expected contains the graph edges whose dyndep binding names this file.
// Resolves by File::by_output identity without changing the graph.
std::vector<BoundDyndep> bind_dyndep(
    const DyndepFile &, const File &,
    const std::vector<std::shared_ptr<const Edge>> &expected);

// Loads existing local material only for the selected graph closure. Returns
// owned edge copies with bound dependencies, preserving the caller's graph.
// No producer recipe is executed or used to guess missing dyndep contents.
File materialize_dyndep(Context&, const File&);

} // namespace cx::migration::ninja
