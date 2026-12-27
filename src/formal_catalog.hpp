// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "arguments.hpp"
#include "formal_arguments.hpp"

namespace cx::formal {
// Root discovery describes the same canonical names. Execution dispatches
// directly to formal::entry before generic Catalog parsing.
inline void describe_command(cli::Catalog& app,CommandRequest& metadata,bool& json) {
    auto* c=app.command(command_name,command_description);
    c->option("operation",metadata.operation,"observe or strict")->choices({observe_name,strict_name})->required();
    c->option("sources",metadata.sources,"Two ordered C++ sources for observe, one for strict")->list()->required();
    c->option(cxc_option,metadata.compiler,cxc_description)->required();
    c->option(out_option,metadata.output,out_description)->required();
    c->option(edition_option,metadata.edition,edition_description)->choices({"23","26","29"});
    c->option(include_option,metadata.includes,include_description)->repeat();
    c->flag(json_option,json,json_description);
}
}
