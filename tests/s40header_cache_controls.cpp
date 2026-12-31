// SPDX-License-Identifier: Apache-2.0
// Host-only controls for the projection, collision index, rejection accounting
// and live consistency barriers. All fixtures live in a new test directory.
#include "native_incremental_cache.hpp"
#include <iostream>
#include <thread>

namespace {
using namespace cx;
using namespace cx::native_dependency_detail;

void require(bool ok,const char* message) {
    if(!ok)throw std::runtime_error(message);
}

Strings colliding(std::size_t count) {
    // Differ at unsampled bytes in an otherwise identical prefix.
    Strings rows;
    for(std::size_t i=0;i<count;++i) {
        rows.push_back("/"+std::to_string(i+100)+"/long/shared/directory/file.hpp");
        require(path_hint(rows.front())==path_hint(rows.back()),"test needs a colliding spelling");
    }
    return rows;
}

void capacity() {
    const auto limit=native_incremental_path_limit;
    PathIndex paths(limit,limit);
    Projection rows;
    Strings names;
    names.reserve(2*limit);
    std::set<std::size_t> slots;
    bool opened=false;
    for(std::size_t i=0;i<1000000&&names.size()<2*limit;++i) {
        auto candidate="/f/"+std::to_string(i);
        if(!slots.insert(path_hint(candidate)%(4*limit)).second)continue;
        names.push_back(std::move(candidate));
        const auto& name=names.back();
        const bool probe=rows.inputs.size()==limit;
        require(paths.add(name,rows,probe,opened)&&!opened,"lost in-budget path");
        if(probe)rows.absent.push_back(name);
        else rows.inputs.push_back({name,{},0,0,0});
    }
    require(rows.inputs.size()==limit&&rows.absent.size()==limit,"did not fill table");
    require(!paths.add(names.back(),rows,true,opened),"duplicate final negative");
    require(paths.add(names[limit-1],rows,true,opened)&&opened,"last positive probe");
    require(!paths.add(names[limit-1],rows,true,opened),"duplicate final positive");
}

void collisions() {
    const auto names=colliding(3);
    const auto& a=names[0];
    const auto& b=names[1];
    const auto& c=names[2];
    Observations table;
    for(unsigned i=0;i<256;++i)table.store("/prefix/"+std::to_string(i),{});
    table.store(a,{string(64,'f'),1,2,3});
    table.store(b,{});
    const auto* identity=table.find(a);
    require(identity&&identity->inode==2&&table.find(a)==identity&&table.index_hits==1,"index not used");
    require(!table.find(c),"missing path confused with present");
    require(table.find(b)&&table.find(b)->digest.empty()&&table.find(a)==identity,"colliding absence");
    for(unsigned i=0;i<1024;++i)table.store("/after/"+std::to_string(i),{});
    require(table.find(a)==identity&&table.find(b)->digest.empty(),"insertion invalidated observation");
    bool duplicate=false;
    try{table.store(b,{"wrong"});}catch(const internal::Failure& e){duplicate=e.code=="incremental";}
    require(duplicate&&table.find(b)->digest.empty(),"overwrote observation");

    // Synthetic writer shape only. Never used to grant a physical hit.
    auto report=[](const string& source,const string& probes,std::size_t attempts) {
        return string(R"({"schema":"cxc.native-tu-dependencies.v1","scope":"native-tu-dependencies-v1","accepted":true,"target":"linux-x64","cxxEdition":29,"source":")")
          +source+R"(","object":"/unit.o","objectBytes":1,"safety":"ordinary-native","complete":true,"cacheable":true,"volatileTime":false,"resourceEmbed":false,"probeAttempts":)"
          +std::to_string(attempts)+R"(,"inputBytes":1,"inputIdentities":1,"inputs":[{"path":")"
          +source+R"(","device":1,"inode":2,"bytes":1,"sha256":")"+string(64,'0')+R"("}],"includeProbes":[)"+probes+"]}";
    };
    const auto probe=[](const string& path,bool opened) {
        return "{\"path\":\""+path+"\",\"opened\":"+(opened?"true":"false")+"}";
    };
    const string success=report(a,probe(b,false)+","+probe(a,true)+","+probe(c,false),3);
    const auto good=Reader(success).read(a,29);
    require(good&&good->inputs.size()==1&&good->absent==std::vector<std::string_view>{b,c},"colliding probe lost");
    for(const auto& probes:{probe(a,false),probe(b,true),probe(a,true)+","+probe(a,true),
                            probe(b,false)+","+probe(b,false),probe(b,false)+","+probe(b,true)}) {
        const auto invalid=report(a,probes,2);
        require(!Reader(invalid).read(a,29),"duplicate or contradictory compact probe");
    }
    auto duplicate_input=success;
    auto row=duplicate_input.find("{\"path\":");
    auto end=duplicate_input.find('}',row)+1;
    duplicate_input.insert(end,","+duplicate_input.substr(row,end-row));
    duplicate_input.replace(duplicate_input.find("\"inputIdentities\":1"),19,"\"inputIdentities\":2");
    duplicate_input.replace(duplicate_input.find("\"inputBytes\":1"),14,"\"inputBytes\":2");
    require(!Reader(duplicate_input).read(a,29)&&native_tu_dependency_report(duplicate_input,path(a),29),
            "repeated input should fall back");

    // 1 input + 64 probes use a 256-entry table. The 65th colliding
    // name must cause a safe fallback, even though the report is valid.
    const auto cluster=colliding(65);
    string misses;
    for(std::size_t n=1;n<cluster.size();++n) {
        if(n>1)misses+=',';
        misses+=probe(cluster[n],false);
    }
    const auto heavy=report(cluster.front(),misses,64);
    const auto full=native_tu_dependency_report(heavy,path(cluster.front()),29);
    require(!Reader(heavy).read(cluster.front(),29)&&full&&full->cacheable&&full->absent_paths.size()==64,
            "long cluster did not take the general path");
}

void put(const Path& name,const string& data) {
    std::ofstream out(name,std::ios::binary);
    out<<data;
    out.close();
    require(!out.fail(),"fixture write failed");
}

void refusals(const Path& root) {
    const auto parent=root/".cx/native-dag";
    const Json context={{"scope","ordinary-native"},{"request","h2-controls"}};
    const auto make=[&]{return NativeIncrementalCache(root,parent,context,{root});};
    const auto receipt=root/".cx/native-incremental"/(hash(context.dump())+".json");
    const auto actual=root/"input.hpp",outside=root.parent_path()/"missing.hpp";
    const auto absent=root/"shadow.hpp",alias=root/"alias";
    fs::create_directories(receipt.parent_path());
    fs::create_directories(parent/"accepted");
    fs::create_directory(root/"other");
    fs::create_directory_symlink(root/"other",alias);
    put(actual,"one");
    auto empty=make();
    require(empty.validation_work().at("receiptState")=="missing","receipt should be absent");
    require(empty.inputs_current(Json::array(),{u8(absent)}),"missing probe failed");
    require(!empty.inputs_current(Json::array(),{u8(actual)})&&
            !empty.inputs_current(Json::array(),{u8(alias/"missing.hpp")})&&
            !empty.inputs_current(Json::array(),{u8(absent),u8(absent)})&&
            !empty.inputs_current(Json::array(),{u8(outside)})&&
            !empty.inputs_current(Json::array(),{u8(root/".."/root.filename()/"missing.hpp")}),
            "unsafe negative probe admitted");

    put(receipt,"{");
    auto broken=make();
    require(!broken.match("link",Json::object())&&broken.validation_work().at("receiptState")=="invalid",
            "invalid historical receipt");
    const Json action={{"kind","ordinary-archive-v1"}};
    const Json identity={{"path",u8(actual)},{"device",1u},{"inode",1u},{"digest",hash("one")},{"bytes",3u}};
    const Json entry={{"action",action},{"outputs",{{"archive",identity}}},
                      {"inputs",Json::array()},{"absent",Json::array()},{"proof",Json::object()}};
    Json actions=Json::object();
    actions["archive/path"]=entry;
    actions["archive/shape"]=entry;
    actions["archive/shape"]["inputs"]=Json::object();
    actions["archive/outside"]=entry;
    actions["archive/outside"]["absent"]=Json::array({u8(outside)});
    actions["archive/changed"]=entry;
    actions["archive/changed"]["absent"]=Json::array({u8(actual)});
    actions["archive/role"]=entry;
    actions["archive/role"]["outputs"]={{"object",identity}};
    actions["archive/role"]["outputs"]["object"]["path"]=u8(parent/"accepted/no-object.o");
    actions["archive/bad"]=nullptr;
    put(receipt,Json{{"schema","cx-native-incremental/1"},{"context",context},{"actions",actions}}.dump());
    auto cache=make();
    for(const auto* id:{"path","shape","outside","changed","role","bad","missing"})
        require(!cache.match("archive/"+string(id),action),"malformed archive accepted");
    require(!cache.match("archive/path",Json::object()),"changed action accepted");
    require(!cache.match("archive/path",Json{{"moduleInputs",Json::array()}}),"changed module inputs accepted");
    require(!cache.previous_scan("unknown",Json::object()),"fabricated scan hit");
    require(!cache.record("archive/fail",action,Json::array(),{}, {},Json::object()),"empty output accepted");
    const auto work=cache.work(),validation=cache.validation_work();
    Json report={{"compiledUnits",0}};
    cache.append_work(report);
    require(report.at("cacheWork")==work&&report.at("cacheValidation")==validation&&
            report.at("compiledUnits")==0,"incremental report changed");
    const auto& archive=validation.at("routes").at("archive");
    require(archive.at("misses").size()==9,"wrong number of miss classes");
    for(const auto* name:{"outputPath","inputShape","inputPath","changedProbe","outputRole",
                          "invalidEntry","missingAction","actionChanged","moduleInputs"})
        require(archive.at("misses").at(name)==1,"misclassified miss");
    require(validation.at("materials").at("invalid").at("archive")==1&&
            validation.at("materials").at("invalid").at("object")==1,"wrong artifact role");
    require(work.at("matchHits")==0&&work.at("matchRequests")==9&&work.at("recordRequests")==1&&
            validation.at("reusable")==false&&validation.at("receiptState")=="accepted"&&
            validation.at("matchHits")==0&&validation.at("matchRequests")==9&&
            validation.at("scanRequests")==1&&validation.at("scanOffers")==0&&
            archive.at("recordRequests")==1&&archive.at("recordsStored")==0&&archive.at("retained")==0,
            "misleading validation counters");

    fs::remove(receipt);
    fs::create_symlink(actual,receipt);
    require(make().validation_work().at("receiptState")=="unreadable","followed receipt symlink");
#if defined(__linux__)
    auto pinned=native_incremental_content(actual);
    require(bool(pinned),"Linux physical input required");
    NativeIncrementalDeps deps;
    deps.observed_inputs.push_back(*pinned);
    for(unsigned i=0;i<320;++i)deps.absent_paths.push_back(u8(root/("miss-"+std::to_string(i))));
    auto live=make();
    require(live.observe(deps)&&live.observe(deps)&&live.observe(deps),"inconsistent live reports");
    live.require_observations();
    const auto blocked=[&] {
        try{live.require_observations();}catch(const internal::Failure& e){return e.code=="incremental";}
        return false;
    };
    std::thread writer([&]{put(path(deps.absent_paths.back()),"shadow");});
    writer.join();
    require(blocked(),"shadow inserted before publication");
    fs::remove(path(deps.absent_paths.back()));
    const auto timestamp=fs::last_write_time(actual);
    put(actual,"two");
    fs::last_write_time(actual,timestamp);
    require(blocked(),"same size/time content edit hidden");
    fs::rename(actual,root/"old");
    put(actual,"one");
    require(blocked(),"replacement identity hidden");
    fs::remove(actual);
    fs::create_symlink(root/"old",actual);
    require(blocked(),"symlink hidden");
    fs::remove(actual);
    fs::rename(root/"old",actual);
    put(actual,"one");
    live.require_observations();
    const auto counts=live.validation_work();
    require(counts.at("observations").at("indexHits")>0&&counts.at("freshReports")==3&&
            counts.at("barriers").at("started")==6&&counts.at("barriers").at("completed")==2,
            "barrier accounting");
#else
    require(!native_incremental_content(actual),"unexpected host admission");
#endif
}
} // namespace

int main(int argc,char** argv) try {
    require(argc==2&&fs::create_directory(path(argv[1])),"provide one new fixture directory");
    capacity();
    collisions();
    refusals(fs::canonical(path(argv[1])));
    std::cout<<"cache controls passed\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr<<error.what()<<"\n";
    return 1;
}
