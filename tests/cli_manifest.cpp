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
    app.command("info","Info");
    app.command("lsp","Protocol");
    auto result = describe_cli_v2(app,"test",[](const string &name){return name=="lsp";});
    assert(result["format"]=="cx-cli/2" && result["schema"]==2);
    const auto& globals = result.at("globalOptions");
    assert(globals.at(0).at("name") == "--directory");
    assert(globals.at(0).at("names") == Json::array({"-C", "--directory"}));
    assert(globals.at(0).at("description") == string(directory_description));
    const auto& paths = globals.at(1).at("supportedPaths");
    assert(paths.size() == 14 && paths.at(0) == Json::array({"project", "config"}));
    assert(paths.at(3) == Json::array({"build"}) && paths.at(13) == Json::array({"pkg", "why"}));
    const auto &commands=result["commands"];
    assert(commands.size()==3);
    auto b=commands[0];
    assert(b["path"]==Json::array({"build"}));
    assert(!b.contains("aliases") && !b.contains("legacyHandler"));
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
    assert(!info.contains("aliases") && !info.contains("legacyHandler"));
    assert(result["work"]["registeredCommands"]==3 && result["work"]["returnedCommands"]==3);
    std::size_t fields=0;for(const auto& c:commands)fields+=c["options"].size();
    assert(result["work"]["declaredFields"]==fields);
    Catalog group("","pkg");group.command("info","Info");group.command("build","Build");
    auto filtered=describe_cli_v2(group,"test",[](const string&){return false;});
    assert(filtered["work"]["registeredCommands"]==1 && filtered["commands"][0]["path"]==Json::array({"pkg","info"}));
    assert(commands[2]["output"]["dedicatedStream"]==true && commands[2]["output"]["json"]==false);
    (void)list;
}
