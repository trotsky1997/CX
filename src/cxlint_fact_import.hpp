#pragma once

#include "cxlint_typed_rules.hpp"
#include "cx.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace cx::lint {

// Imports only records whose explicit source identity matches current_source.
// Diagnostics describe malformed records; valid records may still be used.
std::vector<Finding> import_typed_facts(std::string_view source,
                                        std::string_view current_source,
                                        const Json& document,
                                        std::vector<std::string>& diagnostics);

std::vector<Finding> import_cxc_typed_facts(std::string_view source,
                                            std::string_view current_source,
                                            const Json& report,
                                            std::vector<std::string>& diagnostics);

std::vector<Finding> import_cxc_lowir_facts(std::string_view source,
                                            std::string_view current_source,
                                            const Json& report,
                                            std::vector<std::string>& diagnostics, const Path& directory = {});

} // namespace cx::lint
