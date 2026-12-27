// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "arguments.hpp"
#include "formal_arguments.hpp"

namespace cx::formal {
// Root discovery describes the same canonical names. Execution dispatches
// directly to formal::entry before generic Catalog parsing.
inline void describe_command(cli::Catalog& app,CommandRequest& metadata,bool& json) {
    auto* c=app.command(command_name,command_description);
    c->option("operation",metadata.operation,"check, observe, inspect, compare, rules or inventory")->choices({check_name,observe_name,inspect_name,compare_name,rules_name,inventory_name})->required();
    c->option("inputs",metadata.sources,"One to 32 ordered sources for check, two sources for observe; one receipt for inspect/rules, two for compare; one to eight manifests for inventory")->list()->required();
    c->option(cxc_option,metadata.compiler,"Required for check/observe only: explicit canonical PREFIX/bin/cxc");
    c->option(out_option,metadata.output,"Required for check/observe only: new exclusive evidence directory");
    c->option(edition_option,metadata.edition,edition_description)->choices({"23","26","29"});
    c->option(include_option,metadata.includes,include_description)->repeat();
    c->flag(no_exceptions_option,metadata.no_exceptions,no_exceptions_description);
    c->flag(json_option,json,json_description);
    c->flag(next_option,metadata.next,"Inspect historical frontier (text only)");
}
}
