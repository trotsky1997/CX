// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <memory>

namespace cx::migration {
struct CommandDatabase {
    Path file;
    string digest;
    Json records;
    bool require_configuration = false;
};
using CommandDatabases = std::map<string, std::shared_ptr<const CommandDatabase>>;

CommandDatabases read_command_databases(const Strings &inputs, const Strings &profiles);
Json compare_commands(const CommandDatabases &, const string &profile, const Path &root,
                      const Path &candidate, const Json &receipt, const Json &snapshot);
void recheck_command_databases(const CommandDatabases &, Json &verification);
} // namespace cx::migration
