// SPDX-License-Identifier: Apache-2.0
#include "catalog_conda_repodata_incremental.hpp"
#include <cassert>
#include <stdexcept>
using namespace cx::upstream_native;
using cx::Json;
using cx::string;
int main() {
    const string name = "foo-1.0-h0.conda";
    const Json original_record={{"name","foo"},{"version","1.0"},{"build","h0"},{"subdir","linux-64"},
                                {"build_number",0},{"depends",Json::array({"lib >=1"})}};
    const Json original={{"packages",Json::object()},{"packages.conda",{{name,original_record}}},
                         {"removed",Json::array()}};
    auto update=[&](Json record){return Json{{"op","update"},{"filename",name},{"record",std::move(record)}};};
    auto patch=[](Json operations){return Json{{"operations",std::move(operations)}};};
    auto edited=apply_conda_repodata_incremental(original,patch(Json::array({
        update({{"version","1.0"},{"build_number",1},{"depends",Json::array({"lib >=2"})}})})));
    const auto &row=edited["packages.conda"][name];
    assert(row["name"]=="foo" && row["version"]=="1.0" && row["build"]=="h0" && row["subdir"]=="linux-64");
    assert(row["build_number"]==1 && row["depends"][0]=="lib >=2");
    assert(original["packages.conda"][name]==original_record);

    auto incomplete=original;
    incomplete["packages.conda"][name].erase("subdir");
    auto enriched=apply_conda_repodata_incremental(incomplete,patch(Json::array({update({{"subdir","linux-64"}})})));
    assert(enriched["packages.conda"][name]["subdir"]=="linux-64");
    auto replacement=original_record;replacement["version"]="1.1";
    auto replaced=apply_conda_repodata_incremental(original,patch(Json::array({
        Json{{"op","remove"},{"filename",name}},
        Json{{"op","add"},{"filename",name},{"record",replacement}}
    })));
    assert(replaced["packages.conda"][name]==replacement);

    auto rejects=[&](const char *field,const Json &value){
        const auto saved=original;
        auto operations=Json::array({update({{"license","MIT"}}),update({{field,value}})});
        bool failed=false;
        try{(void)apply_conda_repodata_incremental(original,patch(operations));}
        catch(const std::invalid_argument &e){
            assert(string(e.what())=="update changes declared package identity: "+string(field));
            failed=true;
        }
        assert(failed && original==saved);
    };
    rejects("name","other");
    rejects("version","2.0");
    rejects("build","h1");
    rejects("subdir","win-64");
    rejects("version",nullptr);
}
