// SPDX-License-Identifier: Apache-2.0
#include "../src/native_incremental_cache.hpp"
#include <cassert>
#include <chrono>
#include <iostream>

int main(int argc,char** argv) {
    using namespace cx;
    assert(argc==3);
    const Path root=fs::canonical(argv[1]), example=fs::canonical(argv[2]);
    const auto parent=root/".cx/native-dag", gen=parent/"accepted";
    fs::create_directories(gen);fs::create_directories(root/"later");fs::create_directories(root/"earlier");
    const auto source=root/"main.cpp",header=root/"later/value.hpp",absent=root/"earlier/value.hpp",
        object=gen/"unit.o",depfile=gen/"unit.dependencies.json";
    auto put=[](const Path& file,const string& value) {
        std::ofstream out(file,std::ios::binary|std::ios::trunc);
        out.write(value.data(),value.size());assert(out.good());
    };
    put(source,"int value=41;\n");put(header,"int answer=42;\n");
    fs::copy_file(example,object);
    assert(require_native_dag_object(object)>0);
    const auto initial_object=read(object);
    const auto src_time=fs::last_write_time(source), hdr_time=fs::last_write_time(header);
    const Json context={{"scope","ordinary-native"},{"request","controlled-unit"},{"driverDigest","actual-unit"}};
    const Json action={{"source",u8(source)},{"edition",26},{"mode","ordinary-native"}};
    Json inputs=Json::array();
    for(const auto& p:{source,header}) {
        auto row=native_incremental_content(p);assert(row);
        (*row)["sha256"]=row->at("digest");row->erase("digest");inputs.push_back(*row);
    }
    // Controlled receipt-shape unit: the actual physical files and
    // identities above are observed by the production cache helper.
    // This metadata fixture is not a CXC semantic or Strict proof.
    const Json fact={{"schema","cxc.native-tu-dependencies.v1"},{"scope","native-tu-dependencies-v1"},
        {"accepted",true},{"target","linux-x64"},{"cxxEdition",26},{"source",u8(source)},
        {"object",u8(parent/".pending-accepted/unit.o")},{"objectBytes",fs::file_size(object)},
        {"safety","ordinary-native"},{"complete",true},{"cacheable",true},{"volatileTime",false},
        {"resourceEmbed",false},{"probeAttempts",uint64_t{2}},
        {"inputs",inputs},{"includeProbes",Json::array({{{"path",u8(absent)},{"opened",false}},
                                                {{"path",u8(header)},{"opened",true}}})}};
    unsigned passed=0;
    auto check=[&](bool ok,const char* title){if(!ok)throw std::runtime_error(title);++passed;std::cout<<title<<" PASS\n";};
    auto deps=native_tu_dependency_report(fact,source,26);
    check(deps&&deps->cacheable&&deps->observed_inputs.size()==2&&deps->absent_paths==Strings{u8(absent)},"actual file identity shape");
    check(!native_tu_dependency_report(fact,source,23),"wrong edition refused");
    check(!native_tu_dependency_report(fact,header,26),"wrong source identity refused");
    auto bad=fact;bad["inputs"].erase(std::size_t{0});
    check(!native_tu_dependency_report(bad,source,26),"missing actual source identity");
    bad=fact;bad["inputs"][0]["sha256"]="bogus";
    check(!native_tu_dependency_report(bad,source,26),"bad content identity shape");
    bad=fact;bad["volatileTime"]=true;
    check(!native_tu_dependency_report(bad,source,26),"contradictory volatile cacheable");
    bad["cacheable"]=false;
    auto volatile_report=native_tu_dependency_report(bad,source,26);
    check(volatile_report&&!volatile_report->cacheable,"real noncacheable evidence retained");
    bad=fact;bad["includeProbes"][0]["opened"]=true;
    check(!native_tu_dependency_report(bad,source,26),"opened probe without input refused");
    check(!native_incremental_json(R"({"schema":"a","schema":"b"})"),"duplicate receipt key refused");
    check(!native_tu_dependency_object_matches(fact,source,fs::file_size(object),"ordinary-native"),"wrong associated object refused");
    auto embedded=fact;
    embedded["resourceEmbed"]=true;
    check(!native_tu_dependency_report(embedded,source,26),"unwitnessed embed refused");
    embedded["resourceInputs"]=Json::array({uint64_t{1}});
    auto resource=native_tu_dependency_report(embedded,source,26);
    check(resource&&resource->cacheable&&resource->observed_inputs==deps->observed_inputs,"full resource identity in cache");
    for(const auto& invalid:{Json::array(),Json::array({uint64_t{2}}),Json::array({uint64_t{1},uint64_t{1}}),
                             Json::array({uint64_t{0}}),Json::array({true})}) {
        auto malformed=embedded;malformed["resourceInputs"]=invalid;
        check(!native_tu_dependency_report(malformed,source,26),"bad resource identity refused");
    }
    const auto proof=Json{{"dependencyFacts",fact}};
    put(depfile,fact.dump());
    const auto receipt=root/".cx/native-incremental"/(hash(context.dump())+".json");
    const auto make=[&] {return NativeIncrementalCache(root,parent,context,{root});};
    {
        const auto pin=root/"pinned.bin",alias=root/"alias";
        string buffer;
        auto verify=[&](const string& payload,const char* title) {
            put(pin,payload);
            const auto capture=native_incremental_content(pin,&buffer);
            check(capture&&buffer==payload&&capture==native_incremental_content(pin)&&
                  capture->at("digest")==hash(payload),title);
        };
        auto reject=[&](const Path& p,const char* title) {
            buffer="stale";
            check(!native_incremental_content(p,&buffer)&&buffer.empty(),title);
        };
        verify(string("x\0y",3),"pinned bytes include embedded NUL");
        fs::create_symlink(pin,alias);
        reject(alias,"pinned bytes never read symlink");
        fs::remove(alias);
        put(pin,"");
        reject(pin,"no stale data from empty sidecar");
        verify(string(8u*1024*1024,'a'),"pinned report at exact size limit");
        fs::resize_file(pin,8u*1024*1024+1);
        reject(pin,"over-limit report does not expose prefix");
        fs::remove(pin);
        reject(pin,"failed open clears supplied buffer");
    }
    {
        auto cache=make();
        check(cache.observe(*deps)&&cache.observe(*deps),"consistent shared inputs and misses");
        for(const char* key:{"device","inode","bytes"}) {
            auto changed=*deps;
            changed.observed_inputs.at(0)[key]=changed.observed_inputs.at(0).at(key).get<uint64_t>()^uint64_t{1};
            check(!cache.observe(changed),"conflicting shared input identity");
        }
        auto different=*deps;
        different.observed_inputs.at(0)["digest"]=hash("different");
        check(!cache.observe(different),"conflicting shared digest");
        different=*deps;
        different.absent_paths.push_back(u8(header));
        check(!cache.observe(different),"present file cannot also be absent");
        put(absent,"shadow");
        different=*deps;
        different.observed_inputs.push_back(*native_incremental_content(absent));
        different.absent_paths.clear();
        check(!cache.observe(different),"absent file cannot also be present");
        auto changed_live=[&](){
            try {cache.require_observations();}catch(const internal::Failure& error){return error.code=="incremental";}
            return false;
        };
        check(changed_live(),"publication sees newly created shadow");
        fs::remove(absent);
        put(header,"int answer=43;\n");fs::last_write_time(header,hdr_time);
        check(changed_live(),"publication sees same-size same-time change");
        put(header,"int answer=42;\n");fs::last_write_time(header,hdr_time);
        cache.require_observations();
    }
    {
        auto cache=make();
        check(!cache.match("tu",action),"cold cache miss");
        check(cache.record("tu",action,deps->observed_inputs,deps->absent_paths,
            {{"object",object},{"dependencies",depfile}},proof)&&cache.commit(),"atomic local receipt publication");
    }
    const auto initial_receipt=read(receipt);
    {
        auto cache=make();auto hit=cache.match("tu",action);
        check(hit&&hit->outputs.at("object")==object&&hit->proof==proof,"real warm artifact and proof match");
        cache.remember("tu",*hit);check(cache.commit()&&read(receipt)==initial_receipt,"warm receipt no rewrite");
        const auto work=cache.work();
        check(work.at("matchRequests")==1&&work.at("matchHits")==1&&work.at("inputReadAttempts")==2&&
              work.at("absentProbes")==1&&work.at("outputReadAttempts")==2&&work.at("dependencyProofReads")==1&&
              work.at("receiptWrites")==0&&work.at("unchangedReceipts")==1,"actual cache validation work counters");
    }
    fs::last_write_time(source,src_time+std::chrono::seconds(3));
    check(bool(make().match("tu",action)),"mtime-only source metadata change does not invalidate");
    put(source,"int value=43;\n");fs::last_write_time(source,src_time);
    check(!make().match("tu",action),"same-size same-time source bytes invalidate");
    put(source,"int value=41;\n");fs::last_write_time(source,src_time);
    check(bool(make().match("tu",action)),"restored exact source bytes reusable");
    put(header,"int answer=43;\n");fs::last_write_time(header,hdr_time);
    check(!make().match("tu",action),"same-size same-time included header invalidates");
    put(header,"int answer=42;\n");fs::last_write_time(header,hdr_time);
    put(absent,"int answer=17;\n");
    check(!make().match("tu",action),"new higher-priority actual candidate invalidates");
    fs::remove(absent);fs::create_directory(absent);
    check(!make().match("tu",action),"nonregular formerly absent candidate invalidates");
    fs::remove(absent);
    auto altered=initial_object;altered.back()^=1;put(object,altered);
    check(!make().match("tu",action),"same extent corrupted local object refused");
    put(object,initial_object);
    put(depfile,"{}");
    check(!make().match("tu",action),"altered actual dependency report refused");
    put(depfile,fact.dump());
    check(bool(make().match("tu",action)),"restored complete artifact pair");
    auto bad_receipt=Json::parse(initial_receipt);
    bad_receipt["actions"]["tu"]["inputs"].erase(1);put(receipt,bad_receipt.dump());
    check(!make().match("tu",action),"receipt cannot omit provider-observed dependency");
    put(receipt,"{");
    check(!make().match("tu",action),"malformed receipt miss");
    put(receipt,initial_receipt);
    const auto outside=root/"outside.txt";put(outside,"untouched");
    bad_receipt=Json::parse(initial_receipt);
    bad_receipt["actions"]["tu"]["outputs"]["dependencies"]=*native_incremental_content(outside);
    put(receipt,bad_receipt.dump());
    check(!make().match("tu",action),"arbitrary non-generation artifact refused");
    put(receipt,initial_receipt);
    {
        auto cache=make();auto hit=cache.match("tu",action);assert(hit);
        cache.remember("tu",*hit);
        // Deliberately no commit: simulate failed whole build.
    }
    check(read(receipt)==initial_receipt,"uncommitted attempt preserves prior receipt");
    fs::remove(receipt);fs::create_symlink(outside,receipt);
    {
        auto cache=make();
        check(!cache.match("tu",action)&&!cache.commit()&&read(outside)=="untouched","symlink cache receipt not followed or replaced");
    }
    fs::remove(receipt);put(receipt,initial_receipt);
    const auto parked=root/"parked.cpp";fs::rename(source,parked);fs::create_symlink(parked,source);
    check(!make().match("tu",action),"symlinked observed source not reused");
    fs::remove(source);fs::rename(parked,source);
    check(bool(make().match("tu",action)),"genuine physical source restoration reusable");
    auto other=context;other["target"]="different";
    NativeIncrementalCache isolated(root,parent,other,{root});
    check(!isolated.match("tu",action),"unrelated context has no cache hit");
    std::cout<<"Native incremental cache unit: "<<passed<<" checks passed\n";
}
