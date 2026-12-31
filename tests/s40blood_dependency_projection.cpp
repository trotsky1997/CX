// SPDX-License-Identifier: Apache-2.0
// Differential check against the ordinary CXC sidecars in one real generation.
#include "../src/native_incremental_cache.hpp"
#include <chrono>
#include <iostream>
#include <iterator>

namespace {
using namespace cx;
using Reader=native_dependency_detail::Reader;
using Clock=std::chrono::steady_clock;

void require(bool ok,const string& message) {
    if(!ok)throw std::runtime_error(message);
}

void negatives(const string& bytes,const string& source,int edition) {
    auto refuse=[&](const string& value) {
        require(!Reader(value).read(source,edition),"unexpected compact acceptance");
    };
    auto change=[&](const string& key,const string& replacement) {
        auto where=bytes.find(key);
        require(where!=string::npos,"absent field: "+key);
        auto changed=bytes;
        changed.replace(where,key.size(),replacement);
        refuse(changed);
    };
    require(!Reader(bytes).read(source+"x",edition),"wrong source");
    require(!Reader(bytes).read(source,edition+1),"wrong edition");
    auto floating=bytes;
    auto version=string("\"cxxEdition\":")+std::to_string(edition);
    const auto position=floating.find(version);
    require(position!=string::npos,"missing edition");
    floating.insert(position+version.size(),".0");
    refuse(floating);
    require(!native_tu_dependency_report(floating,path(source),edition),"non-integral edition encoding");
    refuse(bytes+"{}");
    refuse(bytes.substr(0,bytes.rfind('}')));
    change("\"accepted\":true","\"accepted\":false,\"accepted\":true");
    change("\"ordinary-native\"","\"strict\"");
    change("\"cacheable\":true","\"cacheable\":false");
    change("\"volatileTime\":false","\"volatileTime\":true");
    change("\"resourceEmbed\":false","\"resourceEmbed\":true");
    change("\"complete\":true","\"complete\":false");
    change("\"objectBytes\":","\"objectBytes\":0");
    change("\"device\":","\"device\":18446744073709551616");
    change("\"inode\":","\"inode\":-");
    change("\"probeAttempts\":","\"probeAttempts\":65537");
    change("\"sha256\":\"","\"sha256\":\"z");
    change("\"path\":\"/","\"path\":\"\\u002f");
    change("\"path\":\"/","\"path\":\"relative/");
    change("\"opened\":true","\"opened\":false");
    change("\"opened\":false","\"opened\":true");
    auto escaped=bytes;
    escaped.replace(escaped.find("\"path\":\"/")+8,1,"\\u002f");
    auto full=native_tu_dependency_report(escaped,path(source),edition);
    require(full&&full->cacheable,"valid escaped path lost its general parser");
}
} // namespace

int main(int argc,char** argv) {
    require(argc==2,"expected the directory of one Native generation");
    std::size_t total=0,projected=0,bytes_read=0,inputs=0,absent=0;
    Clock::duration reference_time{},projection_time{};
    bool mutated=false;
    for(const auto& item:fs::directory_iterator(path(argv[1]))) {
        if(!u8(item.path()).ends_with(".dependencies.json"))continue;
        std::ifstream in(item.path(),std::ios::binary);
        require(in.good(),"unreadable dependency report");
        const string bytes(std::istreambuf_iterator<char>(in),{});
        auto raw=native_incremental_json(bytes,8u*1024*1024);
        require(bool(raw),"invalid sidecar");
        const auto source=raw->at("source").get<string>();
        const int edition=raw->at("cxxEdition").get<int>();
        ++total;
        bytes_read+=bytes.size();
        const auto t0=Clock::now();
        const auto full=native_tu_dependency_report(bytes,path(source),edition);
        const auto t1=Clock::now();
        const auto compact=Reader(bytes).read(source,edition);
        reference_time+=t1-t0;
        projection_time+=Clock::now()-t1;
        require(bool(full),"production evidence rejected by general parser");
        if(!compact)continue;
        ++projected;
        require(full->cacheable && full->observed_inputs.size()==compact->inputs.size() &&
                full->absent_paths.size()==compact->absent.size(),"different dependency set: "+source);
        for(std::size_t n=0;n<compact->inputs.size();++n) {
            const auto& row=compact->inputs[n];
            const auto& ref=full->observed_inputs.at(n);
            require(ref.at("path").get_ref<const string&>()==row.name &&
                    ref.at("digest").get_ref<const string&>()==row.digest &&
                    ref.at("device")==row.device && ref.at("inode")==row.inode &&
                    ref.at("bytes")==row.bytes,"different file identity: "+source);
            ++inputs;
        }
        for(std::size_t n=0;n<compact->absent.size();++n) {
            require(full->absent_paths[n]==compact->absent[n],"different absent candidate: "+source);
            ++absent;
        }
        for(const auto* field:{"object","objectBytes","safety"})
            require(full->report.at(field)==compact->report.at(field),"different object binding");
        if(!mutated&&!full->absent_paths.empty()&&bytes.find("\"opened\":true")!=string::npos) {
            negatives(bytes,source,edition);
            mutated=true;
        }
    }
    require(mutated&&projected,"provide a production generation with both opened and absent includes");
    std::cout<<"reports="<<total<<" projected="<<projected<<" bytes="<<bytes_read
             <<" inputs="<<inputs<<" missing="<<absent
             <<" generalUs="<<std::chrono::duration_cast<std::chrono::microseconds>(reference_time).count()
             <<" projectionUs="<<std::chrono::duration_cast<std::chrono::microseconds>(projection_time).count()<<"\n";
}
