// SPDX-License-Identifier: Apache-2.0
// Uses the actual production catalog and token functions; no copied parser.
#include "cli_token_routes.hpp"

int main() {
    using namespace cx::cli;
    if (token_boolean("true",4)!=1 || token_boolean("1",1)!=1 ||
        token_boolean("on",2)!=1 || token_boolean("yes",3)!=1 ||
        token_boolean("false",5)!=0 || token_boolean("0",1)!=0 ||
        token_boolean("off",3)!=0 || token_boolean("no",2)!=0) return 1;
    if (token_boolean(nullptr,0)!=-1 || token_boolean("True",4)!=-1 ||
        token_boolean("trueX",5)!=-1 || token_boolean("",0)!=-1 ||
        token_boolean("on",1)!=-1) return 2;
    // Explicit bounded, live, non-NUL-terminated input arrays.
    char group[3]={'p','k','g'};
    char leaf[4]={'i','n','f','o'};
    char boolean[3]={'y','e','s'};
    char nul[4]={'t','r',0,'e'};
    if (token_boolean(boolean,3)!=1 || token_boolean(nul,4)!=-1 ||
        !token_is_group(group,3) || token_is_primary(group,3) ||
        token_find_route(group,3,leaf,3)!=nullptr) return 3;
    const PathRoute* selected=token_find_route(group,3,leaf,4);
    if (!selected || !token_equal(selected->handler,selected->handler_bytes,"info",4)) return 4;
    // The result points to the immutable catalog, not caller-owned bytes.
    group[0]='x'; leaf[0]='x';
    if (!token_equal(selected->group,selected->group_bytes,"pkg",3) ||
        !token_equal(selected->leaf,selected->leaf_bytes,"info",4) ||
        token_find_route(group,3,leaf,4)!=nullptr) return 5;
    if (!token_output_flag("--json",6) || !token_output_flag("--json=",7) ||
        !token_output_flag("--json=invalid",14) || token_output_flag("--jsonx",7) ||
        token_output_flag("--jso",5) || token_output_flag(nullptr,0)) return 6;
    unsigned nc=0;
    for (unsigned i=0;i<sizeof(paths)/sizeof(paths[0]);++i) {
        const PathRoute& p=paths[i];
        if (token_find_route(p.group,p.group_bytes,p.leaf,p.leaf_bytes)!=&p ||
            token_find_handler(p.handler,p.handler_bytes)!=&p ||
            !token_group_owns_handler(p.group,p.group_bytes,p.handler,p.handler_bytes) ||
            !token_is_group(p.group,p.group_bytes)) return 7;
        ++nc;
    }
    if (nc!=sizeof(paths)/sizeof(paths[0]) || nc<1 ||
        token_find_handler("unknown",7)!=nullptr ||
        token_group_owns_handler("pkg",3,"config",6)) return 8;
    for (unsigned i=0;i<sizeof(groups)/sizeof(groups[0]);++i)
        if (!token_is_group(groups[i].text,groups[i].bytes) ||
            token_is_primary(groups[i].text,groups[i].bytes)) return 9;
    for (unsigned i=0;i<sizeof(primary)/sizeof(primary[0]);++i)
        if (!token_is_primary(primary[i].text,primary[i].bytes) ||
            token_is_group(primary[i].text,primary[i].bytes)) return 10;
    return 42;
}
