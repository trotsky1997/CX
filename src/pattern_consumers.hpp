// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "config_patterns.hpp"
#include "pattern_cli.hpp"
namespace cx {
Json apply_pattern_overlays(const Json&,const Json&,const Json&);
inline void normalize_pattern_separators(string &value) {
    for (char &ch : value)
        if (ch == '\\')
            ch = '/';
}
bool valid_workspace_alias(const string& alias);
Json workspace_pattern_members(const Path& root,const Json& specification);
Json select_test_patterns(const Json& cases,const Json& rules);
Json select_diagnostic_patterns(const Json& diagnostics,const Json& rules);
bool match_configuration_patterns(const Json& values,const Json& conditions);
Json explain_patterns(const Json& specification,const Strings& candidates);
Json pattern_problem(const Path& manifest,const string& field,const string& reason);
Json cxc_editor_facts(const Json& observations);
Json cpp2_editor_location(const Json& source_map,const Json& location,bool reverse=false);
} // namespace cx
