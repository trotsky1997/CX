// SPDX-License-Identifier: Apache-2.0
#include "../src/ninja_dyndep.hpp"
#include "../src/native_workflow.hpp"
#include <algorithm>
#include <cstdlib>
using namespace cx;
using namespace cx::migration;
namespace {
template<class T> void require(const T& value) { if (!static_cast<bool>(value)) std::abort(); }
template<class F> void rejects(const string& code,F operation) {
    bool failed=false;
    try { operation(); } catch (const internal::Failure& error) { failed=error.code==code; }
    require(failed);
}
bool has(const Strings& values,const string& name) { return std::find(values.begin(),values.end(),name)!=values.end(); }
}
int main(int argc,char** argv) {
    const Path fixtures=argc>1?path(argv[1]):path(__FILE__).parent_path()/"fixtures/ninja_dyndep";
    Options options; options.arg="ninja";
    {
        Context context(fixtures/"generated",options);
        const auto original=ninja::parse(context);
        const auto producer=original.by_output.at("generated.cpp");
        const auto material=ninja::materialize_dyndep(context,original);
        const auto bound=material.by_output.at("generated.cpp");
        require(bound.get()!=producer.get() && producer->implicit_outputs.empty());
        require(has(bound->implicit_outputs,"generated.hpp") && has(bound->implicit,"extra.txt"));
        require(material.by_output.at("generated.hpp").get()==bound.get());
        require(bound->get("restat",false)=="1" && bound->dyndep_outputs.at("generated.hpp").line==2);
        require(bound->dyndep_material.at("recordOrigin").at("line")==2);
        require(!bound->dyndep_material.at("producerExecuted").get<bool>());
        const auto graph=ninja::lower_graph(context,original);
        const auto& target=graph.targets.at("app");
        require(target.units.size()==1 && target.units[0].file=="generated.cpp");
        require(target.generators.size()==1 && target.generators[0].restat);
        const auto& action=target.generators[0];
        require(has(action.outputs,"generated.hpp") && has(action.inputs,"extra.txt"));
        require(has(action.inputs,"generated.dd") && has(action.order_only,"generated.dd"));
        require(has(target.auxiliary,"config.hpp"));
        const auto normalized=generator_plan(context.root,{{"actions",Json::array({action.data()})}});
        require(normalized.at("actions")[0].at("restat")==true);
        require(target.config().at("native").at("generators").at("actions")[0].at("restat")==true);
        Options denied;
        rejects("tools-not-allowed",[&]{(void)run_generators(context.root,normalized,denied);});
        require(!fs::exists(context.root/"generated.cpp") && !fs::exists(context.root/"generated.hpp"));
    }
    {
        Context context(fixtures/"compile_order",options);
        const auto graph=parse_ninja(context).front();
        require(graph.targets.contains("first.o"));
        const auto& target=graph.targets.at("app");
        require(has(target.build_only,"first.o") && target.dependencies.empty());
        require(target.units.size()==1 && target.units[0].file=="second.cpp");
        bool found=false;
        for (const auto& use : target.provenance)
            if (use.contains("ninjaDyndep")) found=true;
        require(found);
    }
    {
        const std::vector<GeneratedOutputStamp> before{{"stable.hpp",true,true,100},{"new.hpp",true,false,0},
            {"changed.cpp",true,true,110},{"unknown.hpp",false,false,0}};
        const std::vector<GeneratedOutputStamp> after{{"changed.cpp",true,true,111},{"stable.hpp",true,true,100},
            {"unknown.hpp",true,true,500},{"new.hpp",true,true,200}};
        const auto report=generator_restat_report(before,after);
        require(report.at("basis")=="output-mtime" && report.at("changed")==true && report.at("complete")==false);
        require(report.at("unchangedOutputs")==Json::array({"stable.hpp"}));
        require(report.at("changedOutputs").size()==3 && report.at("generatorPruning")==false);
        const auto stable=generator_restat_report({{"x",true,true,5}},{{"x",true,true,5}});
        require(stable.at("complete")==true && stable.at("changed")==false);
        const auto removed=generator_restat_report({{"x",true,true,5}},{{"x",true,false,0}});
        require(removed.at("changed")==true);
    }
}
