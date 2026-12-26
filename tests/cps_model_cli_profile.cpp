// SPDX-License-Identifier: Apache-2.0
#include "cps_model_cli.hpp"
#include "cps_search_work.hpp"
#include <cassert>
#include <fstream>
using namespace cx;
int main(int argc,char** argv){
    assert(argc==2);
    const auto root=fs::absolute(path(argv[1])).lexically_normal();
    auto file=[&](const Path& p){fs::create_directories(p.parent_path());std::ofstream f(p);f<<"{}";};
    const auto env=root/"env",prefix=root/"prefix",second=root/"second";
    const auto f1=env/"Foo"/"cps"/"Foo.cps";
    const auto f2=env/"Foo"/"1.2"/"cps"/"Foo.cps";
    const auto f3=prefix/"lib"/"cps"/"foo"/"2.0"/"foo.cps";
    const auto f4=second/"lib"/"cps"/"Foo"/"Foo.cps";
    for(const auto& p:{f1,f2,f3,f4})file(p);
    cps::SearchOptions roots;roots.environment_paths={env};roots.prefixes={prefix,second};
    cps::SearchWork work;
    auto actual=cps::find_candidates("Foo",roots,{},work);
    assert(actual && *actual==std::vector<Path>({f1,f2,f3,f4}));
    assert(work.roots==3 && work.candidates==4 && work.directory_entries>=2 && work.candidate_probes>=4);
    cps::Limits tiny;tiny.max_directory_entries=1;cps::SearchWork bounded;
    auto refused=cps::find_candidates("Foo",roots,tiny,bounded);
    assert(!refused && refused.error().code=="limit_exceeded");
    assert(!cps::find_candidates("../Foo",roots));
    const auto win=root/"win"/"cps"/"Foo"/"3"/"Foo.cps";file(win);
    cps::SearchOptions windows;windows.windows=true;windows.prefixes={root/"win"};
    auto layout=cps::find_candidates("Foo",windows);
    assert(layout && *layout==std::vector<Path>{win});
    Options opt;opt.cps_operation="resolve";opt.cps_input="Foo.cps";opt.cps_components={"core","Foo@Debug","Bar:headers"};opt.cps_configuration="Release";
    validate_cps_model_options(opt);
    assert(cps_model_requested_components(opt,"Foo")==Strings({"Foo:core@Release","Foo@Debug","Bar:headers@Release"}));
    auto reject=[&](Options bad){try{validate_cps_model_options(bad);assert(false);}catch(const internal::Failure& e){assert(e.code=="cps-input");}};
    auto bad=opt;bad.cps_exact=true;reject(bad);
    bad=opt;bad.cps_paths={"ambient"};reject(bad);
    bad=opt;bad.target="linux-x64";bad.cps_platform="target.json";reject(bad);
    bad=opt;bad.cps_backend="gnu";reject(bad);
    bad=opt;bad.cps_operation="inspect";reject(bad);
    bad=Options{};bad.cps_operation="import";bad.cps_input="Foo.cps";bad.cps_configuration="Debug";reject(bad);
    bad=Options{};bad.cps_operation="resolve";bad.cps_name="Foo";reject(bad);
    assert(cps_model_operation("export-split") && !cps_model_operation("install-package"));
}
