// SPDX-License-Identifier: Apache-2.0
#include "../src/cli_manifest.hpp"
#include <cassert>

int main() {
    using namespace cx;
    using namespace cx::cli;
    Catalog app("");
    string value;
    Strings values;
    int jobs = 0;
    bool offline = false;
    auto build = app.command("build","Build");
    auto arg = build->option("--item", value)->choices({"a","b"});
    auto count = build->option("-j,--jobs", jobs)->between(1,32)->needs(arg);
    auto list = build->option("--features",values)->split(',')->list();
    build->flag("--offline",offline)->excludes(count);
    app.command("show","Show");
    app.command("info","Info");
    app.command("lsp","Protocol");
    auto result = describe_cli_v2(app,"test",[](const string &name){return name=="lsp";});
    assert(result["format"]=="cx-cli/2" && result["schema"]==2);
    const auto &commands=result["commands"];
    assert(commands.size()==3);
    auto b=commands[0];
    assert(b["path"]==Json::array({"build"}));
    assert(b["aliases"].empty());
    bool ar=false, co=false, li=false, off=false;
    for(auto field:b["options"]) {
        if(field["name"]=="--item") {
            ar=true;
            assert(field["validation"]["choices"]==Json::array({"a","b"}));
        } else if(field["name"]=="--jobs") {
            co=true;
            assert(field["arity"]==1 && field["validation"]["min"]==1);
            assert(field["requires"]==Json::array({"--item"}));
            assert(field["names"]==Json::array({"-j","--jobs"}));
        } else if(field["name"]=="--features") {
            li=true;
            assert(field["separator"]=="," && field["variadic"]==true && field["repeated"]==true);
        } else if(field["name"]=="--offline") {
            off=true;
            assert(field["arity"]==0 && field["conflicts"]==Json::array({"--jobs"}));
        }
    }
    assert(ar&&co&&li&&off);
    auto info=commands[1];
    assert(info["path"]==Json::array({"pkg","info"}));
    assert(info["aliases"]==Json::array({Json::array({"info"}),Json::array({"show"})}));
    assert(commands[2]["output"]["dedicatedStream"]==true && commands[2]["output"]["json"]==false);
    (void)list;
}
