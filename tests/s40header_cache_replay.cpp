// SPDX-License-Identifier: Apache-2.0
// Compare dependency normalization and lookup work on archived producer
// reports. Never consult archived device/inode numbers for live file reuse.
#include "native_incremental_cache.hpp"
#include <chrono>
#include <iostream>

namespace {
using namespace cx;
using namespace cx::native_dependency_detail;
using Clock=std::chrono::steady_clock;

void require(bool ok,const char* message) {
    if(!ok)throw std::runtime_error(message);
}

struct Ordered {
    struct Order {
        using is_transparent=void;
        bool operator()(std::string_view l,std::string_view r)const{return l<r;}
    };
    std::map<string,Observation,Order> entries;
    const Observation* find(std::string_view name)const {
        const auto i=entries.find(name);
        return i==entries.end()?nullptr:&i->second;
    }
    void store(string name,Observation value) {
        require(entries.emplace(std::move(name),std::move(value)).second,"duplicate observation");
    }
};

// Identical checks for the original ordered lookup and the production index.
// Filesystem admission and publication are not part of this microbenchmark.
template<class Table>
void replay(Table& table,const Projection& rows) {
    for(const auto& row:rows.inputs) {
        const auto* old=table.find(row.name);
        if(!old)table.store(string(row.name),{string(row.digest),row.device,row.inode,row.bytes});
        else require(old->device==row.device&&old->inode==row.inode&&old->bytes==row.bytes&&
                     old->digest==row.digest,"input identity changed within a graph");
    }
    for(const auto& miss:rows.absent) {
        if(const auto* old=table.find(miss))require(old->digest.empty(),"conflicting probe");
        else table.store(string(miss),{});
    }
}

Projection reference(const NativeIncrementalDeps& full) {
    Projection rows;
    for(const auto& row:full.observed_inputs)
        rows.inputs.push_back({row.at("path").get_ref<const string&>(),row.at("digest").get_ref<const string&>(),
            row.at("device").get<uint64_t>(),row.at("inode").get<uint64_t>(),row.at("bytes").get<uint64_t>()});
    for(const auto& name:full.absent_paths)rows.absent.push_back(name);
    return rows;
}

void compare(const NativeIncrementalDeps& full,const Projection& expected,const Projection& actual) {
    require(actual.inputs.size()==expected.inputs.size()&&actual.absent==expected.absent,"different path set/order");
    for(std::size_t i=0;i<expected.inputs.size();++i) {
        const auto& a=actual.inputs[i];
        const auto& b=expected.inputs[i];
        require(a.name==b.name&&a.digest==b.digest&&a.device==b.device&&a.inode==b.inode&&a.bytes==b.bytes,
                "projected identity differs");
    }
    for(const auto* key:{"object","objectBytes","safety"})
        require(actual.report.at(key)==full.report.at(key),"different object binding");
}
} // namespace

int main() try {
    Ordered ordered;
    Observations indexed;
    std::size_t reports=0,projected=0,bytes=0,inputs=0,absent=0;
    Clock::duration projection{},ordered_time{},index_time{};
    std::size_t length=0,source_length=0;
    int edition=0;
    // One frame consists of three ASCII lengths/version, LF and two blobs.
    // A zero frame is mandatory so that a short pipe is never counted.
    for(;;) {
        require(bool(std::cin>>length>>source_length>>edition)&&std::cin.get()=='\n',"missing frame");
        if(!length) {
            require(!source_length&&!edition&&std::cin.peek()==std::char_traits<char>::eof(),"invalid end");
            break;
        }
        require(length<=8*1024*1024&&source_length&&source_length<=4096&&edition>0,"invalid frame");
        string source(source_length,' '),data(length,' ');
        require(bool(std::cin.read(source.data(),source.size()).read(data.data(),data.size())),"short frame");
        const auto full=native_tu_dependency_report(data,path(source),edition);
        require(full&&full->cacheable,"captured report rejected by general parser");
        const auto normalized=reference(*full);
        const auto start=Clock::now();
        const auto compact=Reader(data).read(source,edition);
        projection+=Clock::now()-start;
        if(compact) {
            ++projected;
            compare(*full,normalized,*compact);
        }
        const auto& rows=compact?*compact:normalized;
        auto measure=[&](auto& table,Clock::duration& time) {
            const auto t=Clock::now();
            replay(table,rows);
            time+=Clock::now()-t;
        };
        if(reports%2)measure(ordered,ordered_time);
        measure(indexed,index_time);
        if(!(reports%2))measure(ordered,ordered_time);
        ++reports;bytes+=length;inputs+=rows.inputs.size();absent+=rows.absent.size();
    }
    require(reports&&projected&&indexed.ordered().size()==ordered.entries.size(),"no data or lost observation");
    auto check=ordered.entries.begin();
    std::size_t negative=0;
    for(const auto& [name,row]:indexed.ordered()) {
        const auto& ref=check->second;
        require(name==check->first&&row.digest==ref.digest&&row.bytes==ref.bytes&&
                row.device==ref.device&&row.inode==ref.inode,"different barrier walk");
        if(row.digest.empty())++negative;
        ++check;
    }
    auto ns=[](Clock::duration d){return std::chrono::duration_cast<std::chrono::nanoseconds>(d).count();};
    std::cout<<Json{{"reports",reports},{"bytes",bytes},{"projected",projected},{"general",reports-projected},
        {"inputs",inputs},{"absent",absent},{"distinctInputs",indexed.ordered().size()-negative},
        {"distinctAbsent",negative},{"indexHits",indexed.index_hits},{"orderedLookupNs",ns(ordered_time)},
        {"indexedLookupNs",ns(index_time)},{"projectionNs",ns(projection)},{"reusable",false}}.dump()<<"\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr<<error.what()<<"\n";
    return 1;
}
