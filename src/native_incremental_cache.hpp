// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_dag_transaction.hpp"
#include "digest.hpp"
#include <atomic>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace cx {
inline constexpr std::size_t native_incremental_path_limit=4096;
inline constexpr std::size_t native_incremental_action_limit=4096;
inline constexpr std::size_t native_incremental_receipt_limit=16u*1024*1024;
inline constexpr std::uint64_t native_incremental_dependency_bytes=16u*1024*1024;

inline bool native_incremental_digest(std::string_view text) {
    if(text.size()!=64)return false;
    for(char c:text)if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')))return false;
    return true;
}
inline std::optional<Json> native_incremental_json(std::string_view bytes,std::size_t limit=native_incremental_receipt_limit) {
    if(bytes.empty()||bytes.size()>limit)return {};
    struct Invalid {};
    std::vector<std::set<string>> objects;
    std::size_t keys=0;
    try {
        auto data=Json::parse(bytes.begin(),bytes.end(),[&](int depth,Json::parse_event_t event,Json& node) {
            if(depth<0||depth>128)throw Invalid{};
            if(event==Json::parse_event_t::object_start)objects.emplace_back();
            else if(event==Json::parse_event_t::object_end)objects.pop_back();
            else if(event==Json::parse_event_t::key &&
                (++keys>(1u<<20)||objects.empty()||!objects.back().insert(node.get<string>()).second))
                throw Invalid{};
            return true;
        },false);
        if(data.is_discarded()||!data.is_object())return {};
        return data;
    } catch(const Invalid&) {return {};}
    catch(const Json::exception&) {return {};}
}
inline bool native_incremental_path_text(const Json& value) {
    if(!value.is_string())return false;
    const auto& text=value.get_ref<const string&>();
    if(text.empty()||text.size()>4096||text.find('\0')!=string::npos)return false;
    return path(text).is_absolute();
}
// The actual cache identity is the consumed bytes and physical file
// identity, not path timestamps. Capture through a pinned Linux fd;
// timestamps only detect mutation during this one observation.
inline std::optional<Json> native_incremental_content(const Path& file,string* sidecar=nullptr) {
    if(sidecar)sidecar->clear();
#if !defined(__linux__)
    // The pinned /proc/self/fd reader and its stat fields are Linux-only.
    // Other hosts can still inspect the dependency report without reuse.
    (void)file;return {};
#else
    try {
        std::error_code error;
        if(!file.is_absolute() || fs::weakly_canonical(file,error)!=file.lexically_normal() || error)return {};
        struct Handle {int fd;~Handle(){if(fd>=0)::close(fd);}} handle{
            ::open(file.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK)};
        if(handle.fd<0)return {};
        struct stat before{},after{},named{};
        if(::fstat(handle.fd,&before)!=0 || !S_ISREG(before.st_mode) || before.st_size<0 ||
           static_cast<uint64_t>(before.st_size)>native_dag_object_limit)return {};
        const auto extent=static_cast<uint64_t>(before.st_size);
        string digest,bytes;
        if(sidecar) {
            // The parser and digest see the same pinned bytes. Never pass a
            // partial buffer to the caller, even if the named file changes.
            if(!extent||extent>8u*1024*1024)return {};
            bytes.resize(static_cast<std::size_t>(extent));
            std::size_t offset=0;
            while(offset<bytes.size()) {
                const auto n=::read(handle.fd,bytes.data()+offset,bytes.size()-offset);
                if(n<=0)return {};
                offset+=static_cast<std::size_t>(n);
            }
            char extra=0;
            if(::read(handle.fd,&extra,1)!=0)return {};
            digest=hash(bytes);
        } else digest=bounded_file_hash(Path("/proc/self/fd")/std::to_string(handle.fd),extent);
        if(::fstat(handle.fd,&after)!=0||::lstat(file.c_str(),&named)!=0||!S_ISREG(named.st_mode)||
           before.st_dev!=after.st_dev||before.st_ino!=after.st_ino||before.st_size!=after.st_size||
           before.st_mtim.tv_sec!=after.st_mtim.tv_sec||before.st_mtim.tv_nsec!=after.st_mtim.tv_nsec||
           before.st_ctim.tv_sec!=after.st_ctim.tv_sec||before.st_ctim.tv_nsec!=after.st_ctim.tv_nsec||
           after.st_dev!=named.st_dev||after.st_ino!=named.st_ino||after.st_size!=named.st_size||
           after.st_mtim.tv_sec!=named.st_mtim.tv_sec||after.st_mtim.tv_nsec!=named.st_mtim.tv_nsec||
           after.st_ctim.tv_sec!=named.st_ctim.tv_sec||after.st_ctim.tv_nsec!=named.st_ctim.tv_nsec||
           fs::weakly_canonical(file,error)!=file.lexically_normal()||error)return {};
        Json identity={{"path",u8(file)},{"device",uint64_t(before.st_dev)},
                       {"inode",uint64_t(before.st_ino)},{"bytes",extent},{"digest",digest}};
        if(sidecar)*sidecar=std::move(bytes);
        return identity;
    }catch(const std::exception&){return {};}
#endif
}
inline bool native_incremental_input_identity(const Json& row) {
    if(!row.is_object()||row.size()!=5||!row.contains("path")||!native_incremental_path_text(row.at("path")))return false;
    for(const char* key:{"device","inode","bytes"})
        if(!row.contains(key)||!row.at(key).is_number_unsigned())return false;
    return row.at("bytes").get<uint64_t>()<=native_dag_object_limit&&row.contains("digest")&&
           row.at("digest").is_string()&&native_incremental_digest(row.at("digest").get_ref<const string&>());
}
struct NativeIncrementalDeps {
    Json report,observed_inputs=Json::array();
    Strings absent_paths;
    bool cacheable=false;
};

// A warm production graph can contain hundreds of MiB of repeated lookup
// rows. Accept only the exact ordinary Linux writer form here. Other JSON
// (including escaped paths, embeds and repeated inputs) uses the full parser.
// As with that parser, a hit still requires observing every live file, lookup
// miss and output and validating the action, object and publication bindings.
namespace native_dependency_detail {
// All views are scoped to the pinned report buffer in match(). Only the
// object binding and observations of distinct paths survive the call.
struct Input {
    std::string_view name,digest;
    uint64_t device,inode,bytes;
};
struct Projection {
    Json report;
    std::vector<Input> inputs;
    std::vector<std::string_view> absent;
};
// Bounded routing hint for paths with long shared roots. Sample the
// prefix, then consume the tail byte-for-byte. It never identifies a
// path: both tables compare complete spellings, including skipped bytes.
inline std::size_t path_hint(std::string_view name) {
    const auto count=name.size();
    std::size_t value=count,i=0;
    for(;i+16<count;i+=6)value=value*131+static_cast<unsigned char>(name[i]);
    for(;i<count;++i)value=value*131+static_cast<unsigned char>(name[i]);
    return value^(value>>16);
}
// Inputs occupy slots 1..N. Once all inputs are consumed, later slots
// address absent names. The high bit distinguishes a second probe from
// the first probe of a file that was already listed as an input.
class PathIndex {
    static constexpr std::uint16_t probed=0x8000;
    static_assert(2*native_incremental_path_limit<probed);
    std::vector<std::uint16_t> slots_;
public:
    PathIndex(std::size_t inputs,std::uint64_t attempts) {
        const auto probes=attempts>native_incremental_path_limit?native_incremental_path_limit:attempts;
        std::size_t capacity=8;
        while(capacity<2*(inputs+probes))capacity*=2;
        slots_.resize(capacity);
    }
    // A hash selects a starting slot only. Collisions require a full
    // byte comparison. Every index names an earlier, completed row.
    // A long cluster falls back to the ordinary strict JSON reader.
    bool add(std::string_view name,const Projection& rows,bool probe,bool& opened) {
        const auto mask=slots_.size()-1;
        auto cursor=path_hint(name)&mask;
        for(std::size_t step=0;step<64 && step<slots_.size();++step) {
            auto& slot=slots_[cursor];
            if(!slot) {
                slot=static_cast<std::uint16_t>(rows.inputs.size()+rows.absent.size()+1);
                if(probe)slot|=probed;
                opened=false;
                return true;
            }
            const std::size_t index=(slot & (probed-1))-1;
            const auto prior=index<rows.inputs.size()?rows.inputs[index].name:rows.absent[index-rows.inputs.size()];
            if(prior.size()==name.size()&&prior==name) {
                if(!probe||(slot&probed))return false;
                slot|=probed;
                opened=true;
                return true;
            }
            cursor=(cursor+1)&mask;
        }
        return false;
    }
};
class Reader {
    std::string_view remaining;
    std::size_t path_bytes=0;
    bool take(std::string_view piece) {
        if(!remaining.starts_with(piece))return false;
        remaining.remove_prefix(piece.size());
        return true;
    }
    bool number(std::uint64_t& out) {
        if(remaining.empty()||remaining.front()<'0'||remaining.front()>'9')return false;
        out=0;
        if(take("0"))return true; // the caller must consume a delimiter next
        while(!remaining.empty()) {
            const auto c=remaining.front();
            if(c<'0'||c>'9')break;
            const auto digit=static_cast<unsigned>(c-'0');
            if(out>(UINT64_MAX-digit)/10)return false;
            out=10*out+digit;
            remaining.remove_prefix(1);
        }
        return true;
    }
    bool absolute(std::string_view& name) {
        if(!take("\"")||remaining.empty()||remaining.front()!='/')return false;
        const auto end=remaining.find('"');
        if(end>4096)return false;
        name=remaining.substr(0,end);
        for(unsigned char c:name)if(c<' '||c>126||c=='\\')return false;
        remaining.remove_prefix(end+1);
        return true;
    }
    bool lookup(std::string_view& name) {
        if(!take("{\"path\":")||!absolute(name))return false;
        path_bytes+=name.size();
        return path_bytes<=1024*1024;
    }
public:
    explicit Reader(std::string_view data):remaining(data){}
    std::optional<Projection> read(const string& source,int edition) {
        Projection result;
        std::string_view file,object;
        uint64_t version=0,extent=0,attempts=0,total=0,identities=0;
        if(remaining.size()>8u*1024*1024 || edition<0 ||
           !take("{\"schema\":\"cxc.native-tu-dependencies.v1\",\"scope\":\"native-tu-dependencies-v1\","
                 "\"accepted\":true,\"target\":\"linux-x64\",\"cxxEdition\":")||
           !number(version)||version!=static_cast<uint64_t>(edition)||
           !take(",\"source\":")||!absolute(file)||file!=source||
           !take(",\"object\":")||!absolute(object)||!take(",\"objectBytes\":")||
           !number(extent)||!extent||extent>native_dag_object_limit||
           !take(",\"safety\":\"ordinary-native\",\"complete\":true,\"cacheable\":true,"
                 "\"volatileTime\":false,\"resourceEmbed\":false,\"probeAttempts\":")||
           !number(attempts)||attempts>65536||
           !take(",\"inputBytes\":")||!number(total)||total>native_incremental_dependency_bytes||
           !take(",\"inputIdentities\":")||!number(identities)||identities>native_incremental_path_limit||
           !take(",\"inputs\":["))return {};
        PathIndex paths(static_cast<std::size_t>(identities),attempts);
        bool opened=false;
        result.inputs.reserve(static_cast<std::size_t>(identities));
        bool source_seen=false;
        do {
            std::string_view name;
            uint64_t device=0,inode=0,size=0;
            if(result.inputs.size()>=identities||!lookup(name)||!paths.add(name,result,false,opened)||
               !take(",\"device\":")||!number(device)||!take(",\"inode\":")||!number(inode)||
               !take(",\"bytes\":")||!number(size)||size>total||
               !take(",\"sha256\":\"")||remaining.size()<66)return {};
            const auto digest=remaining.substr(0,64);
            remaining.remove_prefix(64);
            if(!native_incremental_digest(digest)||!take("\"}"))return {};
            total-=size;
            if(name==file)source_seen=true;
            result.inputs.push_back({name,digest,device,inode,size});
        }while(take(","));
        if(!source_seen||result.inputs.size()!=identities||total||!take("],\"includeProbes\":["))return {};
        std::size_t seen=0;
        if(!take("]")) {
            do {
                std::string_view name;
                if(seen>=native_incremental_path_limit||seen>=attempts||
                   !lookup(name)||!paths.add(name,result,true,opened)||!take(",\"opened\":"))return {};
                ++seen;
                if(opened) {
                    if(!take("true}"))return {};
                } else {
                    if(!take("false}"))return {};
                    result.absent.push_back(name);
                }
            }while(take(","));
            if(!take("]"))return {};
        }
        if(!take("}")||(!remaining.empty()&&remaining!="\n"))return {};
        // Only the compact cache consumes this projection. Fresh compilation
        // and external report users continue to receive the full document.
        result.report={{"object",string(object)},{"objectBytes",extent},{"safety","ordinary-native"}};
        return result;
    }
};
// The map owns observations for one invocation and retains the original
// ordered traversal at each consistency barrier. Map insertions do not
// invalidate stored entries. No entry is erased or updated. The caller
// serializes all access under observations_mutex_.
struct Observation {
    // A present empty file still has a full digest.
    string digest;
    uint64_t device=0,inode=0,bytes=0;
};
class Observations {
    struct PathOrder {
        using is_transparent=void;
        bool operator()(std::string_view a,std::string_view b)const {return a<b;}
    };
    using Entries=std::map<string,Observation,PathOrder>;
    Entries rows_;
    // A bounded index for repeated paths. A collision or empty slot falls
    // through to the map. Never retain a view into a dependency sidecar.
    std::vector<const Entries::value_type*> recent_;
    static constexpr std::size_t slots=4*native_incremental_path_limit;
    static_assert((slots&(slots-1))==0);
public:
    std::uint64_t index_hits=0;
    Observations()=default;
    Observations(const Observations&)=delete;
    Observations& operator=(const Observations&)=delete;
    const Observation* find(std::string_view name) {
        if(rows_.size()>=256 && recent_.empty())recent_.resize(slots);
        std::size_t index=0;
        if(!recent_.empty()) {
            index=path_hint(name)&(slots-1);
            const auto* row=recent_[index];
            if(row && row->first.size()==name.size() &&
               std::string_view(row->first.data(),row->first.size())==name) {
                ++index_hits;
                return &row->second;
            }
        }
        const auto found=rows_.find(name);
        if(found==rows_.end())return nullptr;
        if(!recent_.empty())recent_[index]=&*found;
        return &found->second;
    }
    void store(string name,Observation value) {
        if(!rows_.emplace(std::move(name),std::move(value)).second)
            fail("incremental","duplicate validated Native observation");
    }
    const Entries& ordered()const {return rows_;}
};
} // namespace native_dependency_detail

// Normalize real producer observations only. Valid incomplete / volatile
// evidence can be exposed to the caller but can never create a cache hit.
inline std::optional<NativeIncrementalDeps> native_tu_dependency_report(
        Json facts,const Path& source,int edition) {
    try {
        if(!facts.is_object()||facts.at("schema")!="cxc.native-tu-dependencies.v1"||
           facts.at("scope")!="native-tu-dependencies-v1"||facts.at("accepted")!=true||
           facts.at("target")!="linux-x64"||facts.at("source")!=u8(source)||
           !facts.at("cxxEdition").is_number_integer()||facts.at("cxxEdition")!=edition||
           !native_incremental_path_text(facts.at("object"))||
           !facts.at("objectBytes").is_number_unsigned()||facts.at("objectBytes")==0||
           facts.at("objectBytes").get<uint64_t>()>native_dag_object_limit||
           (facts.at("safety")!="strict"&&facts.at("safety")!="ordinary-native")||
           !facts.at("complete").is_boolean()||!facts.at("cacheable").is_boolean()||
           !facts.at("volatileTime").is_boolean()||!facts.at("resourceEmbed").is_boolean()||
           !facts.at("probeAttempts").is_number_unsigned()||
           !facts.at("inputs").is_array()||!facts.at("includeProbes").is_array())return {};
        const auto& inputs=facts.at("inputs");
        const auto& probes=facts.at("includeProbes");
        if(inputs.size()>native_incremental_path_limit||probes.size()>native_incremental_path_limit)return {};
        NativeIncrementalDeps result;
        result.cacheable=facts.at("cacheable")==true;
        const bool complete=facts.at("complete")==true;
        if(result.cacheable&&(!complete||facts.at("volatileTime")==true))return {};
        std::map<string,std::size_t> consumed;
        std::size_t text_bytes=0;
        uint64_t raw_bytes=0;
        bool source_seen=false;
        for(const auto& row:inputs) {
            if(!row.is_object()||row.size()!=5||!native_incremental_path_text(row.at("path"))||
               !row.at("device").is_number_unsigned()||!row.at("inode").is_number_unsigned()||
               !row.at("bytes").is_number_unsigned()||!row.at("sha256").is_string()||
               !native_incremental_digest(row.at("sha256").get_ref<const string&>()))return {};
            const auto name=row.at("path").get<string>();
            const auto extent=row.at("bytes").get<uint64_t>();
            if(extent>native_incremental_dependency_bytes-raw_bytes)return {};
            text_bytes+=name.size();if(text_bytes>1024*1024)return {};
            raw_bytes+=extent;
            Json identity={{"path",name},{"device",row.at("device")},{"inode",row.at("inode")},
                           {"bytes",extent},{"digest",row.at("sha256")}};
            auto inserted=consumed.emplace(name,result.observed_inputs.size());
            if(!inserted.second) {
                if(result.cacheable && result.observed_inputs.at(inserted.first->second)!=identity)return {};
            } else result.observed_inputs.push_back(std::move(identity));
            if(name==u8(source))source_seen=true;
        }
        std::map<string,bool> candidates;
        for(const auto& row:probes) {
            if(!row.is_object()||row.size()!=2||!native_incremental_path_text(row.at("path"))||
               !row.at("opened").is_boolean())return {};
            const auto name=row.at("path").get<string>();
            text_bytes+=name.size();if(text_bytes>1024*1024)return {};
            const bool opened=row.at("opened").get<bool>();
            auto inserted=candidates.emplace(name,opened);
            if(!inserted.second&&inserted.first->second!=opened&&result.cacheable)return {};
            if(result.cacheable&&opened!=consumed.contains(name))return {};
            if(inserted.second&&!opened)result.absent_paths.push_back(name);
        }
        // A reusable embed is a physical member of the ordinary input
        // ledger. Its complete content and path are checked again on a
        // cache hit, including bytes outside a selected offset or limit.
        if(facts.at("resourceEmbed")==true && complete) {
            const auto& embedded=facts.at("resourceInputs");
            if(!embedded.is_array()||embedded.empty()||embedded.size()>inputs.size())return {};
            std::size_t next=0;
            for(const auto& raw:embedded) {
                if(!raw.is_number_unsigned())return {};
                const auto index=raw.get<std::size_t>();
                if(index<next||index>=inputs.size())return {};
                const auto name=inputs.at(index).at("path").get<string>();
                const auto found=candidates.find(name);
                if(found==candidates.end()||!found->second||!consumed.contains(name))return {};
                next=index+1;
            }
        } else if(facts.at("resourceEmbed")==false && facts.contains("resourceInputs"))return {};
        if(result.cacheable&&(!source_seen||facts.at("probeAttempts").get<uint64_t>()>65536||
           facts.at("probeAttempts").get<uint64_t>()<probes.size()))return {};
        result.report=std::move(facts);
        return result;
    }catch(const Json::exception&){return {};}
    catch(const std::exception&){return {};}
}
inline std::optional<NativeIncrementalDeps> native_tu_dependency_report(
        std::string_view bytes,const Path& source,int edition) {
    auto facts=native_incremental_json(bytes,8u*1024*1024);
    if(!facts)return {};
    return native_tu_dependency_report(std::move(*facts),source,edition);
}
inline std::optional<NativeIncrementalDeps> native_tu_dependency_report(
        const string& bytes,const Path& source,int edition) {
    return native_tu_dependency_report(std::string_view(bytes),source,edition);
}
inline bool native_tu_dependency_object_matches(const Json& report,const Path& raw_object,
                                              uint64_t bytes,std::string_view safety) {
    try{return report.at("object")==u8(raw_object)&&report.at("objectBytes")==bytes&&
               report.at("safety")==string(safety);}
    catch(const Json::exception&){return false;}
}
struct NativeIncrementalHit {
    std::map<string,Path> outputs;
    Json proof,record;
    std::optional<NativeIncrementalDeps> verified;
};

// Workspace-private cache only. Prior generations are never touched by
// failures; receipt publication follows successful whole-generation commit.
// This is not an authenticator for caches supplied by another user/process;
// the current product route never accepts such paths or default Strict hits.
class NativeIncrementalCache {
    Path receipt_,artifact_parent_;
    Json context_,prior_=Json::object(),next_=Json::object();
    std::vector<Path> input_roots_;
    mutable std::mutex mutex_;
    std::optional<string> initial_;
    bool writable_=true;
    struct Counters {
        std::atomic<uint64_t> matchRequests{0},matchHits{0},inputReadAttempts{0},inputReadBytes{0},
            absentProbes{0},outputReadAttempts{0},outputReadBytes{0},dependencyProofReads{0},
            dependencyProofBytes{0},projectedProofs{0},recordRequests{0},recordsStored{0},commitRequests{0},
            receiptWrites{0},unchangedReceipts{0};
    };
    mutable Counters work_;
    // A bootstrap graph has many hundreds of identical include lookups.
    // Keep one content observation per spelling for this invocation only.
    // Each consistency barrier below rereads the live filesystem.
    mutable std::mutex observations_mutex_;
    using Observation=native_dependency_detail::Observation;
    mutable native_dependency_detail::Observations observations_;
    struct SharedCounts {
        uint64_t freshInputs=0,freshAbsent=0,repeatInputs=0,repeatAbsent=0;
        uint64_t barriers=0,completed=0,barrierInputs=0,barrierAbsent=0;
    };
    // Updated only under observations_mutex_, never atomics per lookup row.
    mutable SharedCounts shared_;
    enum class Miss {
        ok,missingAction,invalidEntry,actionChanged,moduleInputs,sidecarBinding,inlineProof,inputShape,
        inputPath,inputRead,inputIdentity,inputContent,changedProbe,conflictingProbe,outputShape,outputPath,
        outputRole,outputRead,outputIdentity,dependencyReport,notCacheable,objectBinding,physicalProof,last
    };
    enum class Route {scan,unit,archive,link,other,last};
    struct Validation {
        std::atomic<uint64_t> misses[static_cast<unsigned>(Miss::last)]{};
        std::atomic<uint64_t> projection{0},document{0},embeddedProof{0},outputsOnly{0};
        std::atomic<uint64_t> retained{0},requested{0},stored{0};
    };
    mutable Validation routes_[static_cast<unsigned>(Route::last)]{};
    mutable std::atomic<uint64_t> scans_{0},offers_{0},fresh_reports_{0};
    // Record publication work by role, independently of match() requests.
    // Unknown artifact labels never create new keys or retain their spelling.
    struct Materials {
        std::atomic<uint64_t> object{0},bmi{0},module{0},dependencies{0},diagnostics{0},
            impact{0},archive{0},executable{0},other{0};
        void observe(std::string_view role) {
            if(role=="object")count(object);
            else if(role=="bmi")count(bmi);
            else if(role=="moduleReport")count(module);
            else if(role=="dependencies")count(dependencies);
            else if(role=="diagnostics")count(diagnostics);
            else if(role=="impact")count(impact);
            else if(role=="archive")count(archive);
            else if(role=="app"||role=="executable")count(executable);
            else count(other);
        }
        Json data()const {
            const auto read=[](const std::atomic<uint64_t>& v){return v.load(std::memory_order_relaxed);};
            return {{"object",read(object)},{"bmi",read(bmi)},{"moduleReport",read(module)},
                {"dependencies",read(dependencies)},{"diagnostics",read(diagnostics)},{"impact",read(impact)},
                {"archive",read(archive)},{"executable",read(executable)},{"other",read(other)}};
        }
    };
    mutable Materials invalid_;
    Materials retained_,stored_;
    const char* receipt_state_="missing";
    Validation& route(const string& id,const Json& action)const {
        auto tag=action.contains("source")?Route::unit:id=="link"?Route::link:
                 id.starts_with("archive/")?Route::archive:Route::other;
        return routes_[static_cast<unsigned>(tag)];
    }
    static Miss action_difference(const Json& prior,const Json& current) {
        const bool before=prior.contains("moduleInputs"),after=current.contains("moduleInputs");
        if(before!=after||(before&&prior.at("moduleInputs")!=current.at("moduleInputs")))return Miss::moduleInputs;
        return Miss::actionChanged;
    }
    std::optional<NativeIncrementalHit> miss(Validation& route,Miss reason)const {
        count(route.misses[static_cast<unsigned>(reason)]);
        return {};
    }
    std::optional<NativeIncrementalHit> miss(Validation& route,Miss reason,std::string_view output)const {
        invalid_.observe(output);
        return miss(route,reason);
    }
    static bool compact(const Json& action) {
        return action.is_object() && action.value("evidence",string{})=="native-sidecar-v1";
    }
    static void count(std::atomic<uint64_t>& counter,uint64_t amount=1) {
        counter.fetch_add(amount,std::memory_order_relaxed);
    }

    static bool beneath(const Path& root,const Path& file) {
        const auto normalized=file.lexically_normal();
        auto a=root.begin(),b=normalized.begin();
        for(;a!=root.end();++a,++b)if(b==normalized.end()||*a!=*b)return false;
        return b!=normalized.end();
    }
    bool allowed_input(const Path& file)const {
        if(!file.is_absolute())return false;
        for(const auto& root:input_roots_) {
            if(!beneath(root,file))continue;
            // Do not follow a forged receipt's absolute path or ".."
            // across the trusted project/SDK root before a content read.
            auto a=root.begin(),b=file.begin();
            for(;a!=root.end()&&b!=file.end()&&*a==*b;++a,++b){}
            if(a!=root.end())continue;
            std::size_t depth=0;
            bool valid=true;
            for(;b!=file.end();++b) {
                if(*b=="."||b->empty())continue;
                if(*b==".."){if(!depth){valid=false;break;}--depth;}
                else ++depth;
            }
            if(!valid||!depth)continue;
            std::error_code error;
            if(fs::weakly_canonical(file,error)==file.lexically_normal()&&!error)return true;
        }
        return false;
    }
    bool allowed_output(const Path& file)const {
        if(!file.is_absolute()||file!=file.lexically_normal()||
           file.parent_path().parent_path()!=artifact_parent_||
           !native_dag_leaf(file.filename().string()))return false;
        const auto generation=file.parent_path().filename().string();
        if(!native_dag_leaf(generation)||generation.starts_with("."))return false;
        std::error_code error;
        return fs::weakly_canonical(file,error)==file&&!error;
    }
    static std::optional<string> bytes(const Path& file) {
        std::error_code error;
        const auto status=fs::symlink_status(file,error);
        if(error||!fs::is_regular_file(status))return {};
        const auto size=fs::file_size(file,error);
        if(error||size>native_incremental_receipt_limit)return {};
        std::ifstream in(file,std::ios::binary);
        string result(static_cast<std::size_t>(size),'\0');
        if(!in||!in.read(result.data(),result.size())||in.peek()!=std::char_traits<char>::eof())return {};
        return result;
    }
    static bool is_exec(const Path& file) {
        std::ifstream in(file,std::ios::binary);
        std::array<unsigned char,20> head{};
        std::error_code error;
        if(!in.read(reinterpret_cast<char*>(head.data()),head.size()))return false;
        return head[0]==0x7f&&head[1]=='E'&&head[2]=='L'&&head[3]=='F'&&head[4]==2&&head[5]==1&&
            head[16]==2&&head[17]==0&&head[18]==62&&head[19]==0&&
            (fs::status(file,error).permissions()&fs::perms::owner_exec)!=fs::perms::none&&!error;
    }
    static bool physical_role(const string& role,const Path& file) {
        if(role=="object") {try{(void)require_native_dag_object(file);return true;}catch(const std::exception&){return false;}}
        if(role=="app"||role=="executable")return is_exec(file);
        return true; // typed/provider proof is separately validated by the caller.
    }
    bool proof_material(const Json& proof,const Json& action,const std::map<string,Path>& files,
                        const Json& identities)const {
        if(!proof.contains("dependencyFacts"))return !action.contains("source");
        if(!files.contains("object")||!files.contains("dependencies"))return false;
        const auto& facts=proof.at("dependencyFacts");
        const auto actual=files.at("object");
        const auto raw=path(facts.at("object").get<string>());
        const auto generation=actual.parent_path().filename().string();
        const auto staged=actual.parent_path().parent_path()/(".pending-"+generation)/actual.filename();
        if(raw!=actual&&raw!=staged)return false;
        const auto safety=action.value("kind",string{})=="provider"?"strict":"ordinary-native";
        if(!native_tu_dependency_object_matches(facts,raw,identities.at("object").at("bytes").get<uint64_t>(),safety))
            return false;
        // The dependency claims in the receipt must be the exact actual
        // producer sidecar, or its one actual selected unit in a batch
        // receipt. Do not trust an independent receipt-only copy.
        count(work_.dependencyProofReads);
        const auto raw_proof=bytes(files.at("dependencies"));
        if(raw_proof)count(work_.dependencyProofBytes,raw_proof->size());
        const auto physical=raw_proof?native_incremental_json(*raw_proof,8u*1024*1024):std::nullopt;
        if(!physical)return false;
        if(*physical==facts)return true;
        if(physical->value("schema",string{})!="cxc.native-module-batch.v1"||
           physical->at("accepted")!=true||!physical->at("units").is_array()||
           physical->at("units").size()>32)return false;
        std::size_t matches=0;
        for(const auto& unit:physical->at("units"))
            if(unit.is_object()&&unit.contains("dependencyFacts")&&unit.at("dependencyFacts")==facts)++matches;
        return matches==1;
    }
    static bool proof_inputs(const Json& proof,const Json& action,const Json& inputs,const Strings& absent) {
        if(!proof.is_object())return false;
        if(!proof.contains("dependencyFacts"))return !action.contains("source");
        if(!action.contains("source")||!action.at("source").is_string()||
           !action.contains("edition")||!action.at("edition").is_number_integer())return false;
        const auto dep=native_tu_dependency_report(proof.at("dependencyFacts"),
            path(action.at("source").get<string>()),action.at("edition").get<int>());
        return dep&&dep->cacheable&&dep->observed_inputs==inputs&&dep->absent_paths==absent;
    }
public:
    NativeIncrementalCache(const Path& project,const Path& artifact_parent,const Json& context,
                           std::vector<Path> input_roots)
        :artifact_parent_(artifact_parent),context_(context),input_roots_(std::move(input_roots)) {
        const auto parent=artifact_root(project)/"native-incremental";
        receipt_=parent/(hash(context.dump())+".json");
        std::error_code error;
        if(fs::weakly_canonical(parent,error)!=parent||error){
            receipt_state_="untrustedPath";writable_=false;return;
        }
        if(native_dag_absent(receipt_))return;
        initial_=bytes(receipt_);
        if(!initial_){receipt_state_="unreadable";writable_=false;return;}
        receipt_state_="invalid";
        auto document=native_incremental_json(*initial_);
        if(!document||document->size()!=3||!document->contains("schema")||document->at("schema")!="cx-native-incremental/1"||
           !document->contains("context")||document->at("context")!=context_||
           !document->contains("actions")||!document->at("actions").is_object()||
           document->at("actions").size()>native_incremental_action_limit)return;
        prior_=std::move(document->at("actions"));
        receipt_state_="accepted";
    }
private:
    Miss checked_inputs(const Json& observed_inputs,const Strings& absent_paths)const {
        if(!observed_inputs.is_array()||observed_inputs.size()>native_incremental_path_limit||
           absent_paths.size()>native_incremental_path_limit)return Miss::inputShape;
        std::set<string> names;
        uint64_t total=0;
        for(const auto& row:observed_inputs) {
            if(!native_incremental_input_identity(row))return Miss::inputShape;
            const auto& name=row.at("path").get_ref<const string&>();
            const auto extent=row.at("bytes").get<uint64_t>();
            if(extent>native_dag_generation_bytes-total||!names.insert(name).second)return Miss::inputShape;
            if(!allowed_input(path(name)))return Miss::inputPath;
            total+=extent;
            count(work_.inputReadAttempts);
            const auto actual=native_incremental_content(path(name));
            if(!actual)return Miss::inputRead;
            count(work_.inputReadBytes,actual->at("bytes").get<uint64_t>());
            if(*actual!=row) {
                if(actual->at("inode")!=row.at("inode")||actual->at("device")!=row.at("device"))
                    return Miss::inputIdentity;
                return Miss::inputContent;
            }
        }
        for(const auto& name:absent_paths) {
            if(!names.insert(name).second)return Miss::inputShape;
            if(!allowed_input(path(name)))return Miss::inputPath;
            count(work_.absentProbes);
            if(!native_dag_absent(path(name)))return Miss::changedProbe;
        }
        return Miss::ok;
    }
    // A staged BMI can be named by a compiler report retained in the
    // published generation. Resolve precisely that one rename. The original
    // device, inode, size and content must still agree, and module verification
    // additionally binds the name and semantic interface to the selected BMI.
    Miss observed_file(const string& name,const Observation& expected)const {
        const Path raw=path(name);
        Path file=raw;
        const auto owner=raw.parent_path();
        const auto generation=owner.filename().string();
        if(raw.extension()==".bmi" && owner.parent_path()==artifact_parent_ &&
           generation.starts_with(".pending-") && native_dag_absent(owner)) {
            file=artifact_parent_/generation.substr(9)/raw.filename();
            if(!allowed_output(file))return Miss::inputPath;
        }
        if(!allowed_input(file))return Miss::inputPath;
        count(work_.inputReadAttempts);
        auto actual=native_incremental_content(file);
        if(!actual)return Miss::inputRead;
        count(work_.inputReadBytes,actual->at("bytes").get<uint64_t>());
        if(actual->at("device").get<uint64_t>()!=expected.device ||
           actual->at("inode").get<uint64_t>()!=expected.inode)return Miss::inputIdentity;
        if(actual->at("bytes").get<uint64_t>()!=expected.bytes ||
           actual->at("digest").get_ref<const string&>()!=expected.digest)return Miss::inputContent;
        return u8(raw)==name?Miss::ok:Miss::inputPath;
    }
    Miss observe_input(const native_dependency_detail::Input& row)const {
        const auto* old=observations_.find(row.name);
        if(old) {
            if(old->digest.empty())return Miss::conflictingProbe;
            if(old->device!=row.device||old->inode!=row.inode)return Miss::inputIdentity;
            if(old->bytes!=row.bytes||old->digest!=row.digest)return Miss::inputContent;
            ++shared_.repeatInputs;
            return Miss::ok;
        }
        string name(row.name);
        Observation value{string(row.digest),row.device,row.inode,row.bytes};
        auto result=observed_file(name,value);
        if(result!=Miss::ok)return result;
        observations_.store(std::move(name),std::move(value));
        ++shared_.freshInputs;
        return Miss::ok;
    }
    Miss observe_absent(std::string_view candidate)const {
        if(const auto* old=observations_.find(candidate)) {
            if(!old->digest.empty())return Miss::conflictingProbe;
            ++shared_.repeatAbsent;
            return Miss::ok;
        }
        string name(candidate);
        const auto file=path(name);
        if(!allowed_input(file))return Miss::inputPath;
        count(work_.absentProbes);
        if(!native_dag_absent(file))return Miss::changedProbe;
        observations_.store(std::move(name),Observation{});
        ++shared_.freshAbsent;
        return Miss::ok;
    }
    Miss observe_projection(const native_dependency_detail::Projection& deps)const {
        // Reader has checked all lengths, digest shapes, membership, accounting
        // and syntax before any row can enter the invocation map.
        std::scoped_lock lock(observations_mutex_);
        for(const auto& row:deps.inputs) {
            auto result=observe_input(row);
            if(result!=Miss::ok)return result;
        }
        for(const auto& name:deps.absent) {
            auto result=observe_absent(name);
            if(result!=Miss::ok)return result;
        }
        return Miss::ok;
    }
    Miss observe_report(const NativeIncrementalDeps& deps)const {
        const auto& inputs=deps.observed_inputs;
        if(!inputs.is_array() || inputs.empty() || inputs.size()>native_incremental_path_limit ||
           deps.absent_paths.size()>native_incremental_path_limit)return Miss::inputShape;
        std::scoped_lock lock(observations_mutex_);
        for(const auto& row:inputs) {
            if(!native_incremental_input_identity(row))return Miss::inputShape;
            auto result=observe_input({row.at("path").get_ref<const string&>(),row.at("digest").get_ref<const string&>(),
                                       row.at("device").get<uint64_t>(),row.at("inode").get<uint64_t>(),
                                       row.at("bytes").get<uint64_t>()});
            if(result!=Miss::ok)return result;
        }
        for(const auto& name:deps.absent_paths) {
            auto result=observe_absent(name);
            if(result!=Miss::ok)return result;
        }
        return Miss::ok;
    }
public:
    bool inputs_current(const Json& inputs,const Strings& absent)const {
        return checked_inputs(inputs,absent)==Miss::ok;
    }
    bool observe(const NativeIncrementalDeps& deps)const {
        if(observe_report(deps)!=Miss::ok)return false;
        count(fresh_reports_);
        return true;
    }
    void require_observations()const {
        std::scoped_lock lock(observations_mutex_);
        ++shared_.barriers;
        for(const auto& [name,row]:observations_.ordered()) {
            if(row.digest.empty()) {
                ++shared_.barrierAbsent;
                count(work_.absentProbes);
                if(!allowed_input(path(name))||!native_dag_absent(path(name)))
                    fail("incremental","Native include search result changed during build: "+name);
            } else {
                ++shared_.barrierInputs;
                if(observed_file(name,row)!=Miss::ok)
                    fail("incremental","Native source or include changed during build: "+name);
            }
        }
        ++shared_.completed;
    }
    static bool bound_sidecars(const Json& proof,const Json& identities) {
        if(!proof.is_object() || !identities.contains("object") ||
           !identities.contains("dependencies") || !identities.contains("diagnostics") ||
           proof.contains("dependencyFacts") || proof.at("objectBytes")!=identities.at("object").at("bytes") ||
           proof.at("objectSha256")!=identities.at("object").at("digest") ||
           proof.at("dependencySha256")!=identities.at("dependencies").at("digest") ||
           proof.at("diagnosticSha256")!=identities.at("diagnostics").at("digest") ||
           proof.contains("impactSha256")!=identities.contains("impact") ||
           (identities.contains("impact")&&proof.at("impactSha256")!=identities.at("impact").at("digest")))
            return false;
        return true;
    }
    // Read historical observations only for explanations. A source edit
    // invalidates object reuse but does not make its old interface unreadable.
    // This path never populates the observations used to admit a cache hit.
    std::optional<string> previous_impact(const string& id,const Json& action)const {
        if(!prior_.contains(id)||!compact(action))return {};
        try {
            const auto& entry=prior_.at(id);
            const auto& outputs=entry.at("outputs");
            if(entry.at("action")!=action || !bound_sidecars(entry.at("proof"),outputs) ||
               !outputs.contains("impact") || !native_incremental_input_identity(outputs.at("impact")))return {};
            const auto file=path(outputs.at("impact").at("path").get<string>());
            auto expected=path(outputs.at("object").at("path").get<string>());
            expected.replace_extension(".impact.json");
            if(file!=expected||!allowed_output(file))return {};
            auto data=bytes(file);
            if(!data || data->size()!=outputs.at("impact").at("bytes") ||
               hash(*data)!=outputs.at("impact").at("digest").get<string>())return {};
            return data;
        }catch(const std::exception&){return {};}
    }

    // During module preflight the selected imports are not known yet. All
    // ordinary action arguments and the producer evidence are still checked.
    // An actual TU hit additionally compares the current direct imports.
    std::optional<Json> previous_scan(const string& id,const Json& base)const {
        count(scans_);
        if(!prior_.contains(id) || !compact(base))return {};
        try {
            const auto& full=prior_.at(id).at("action");
            auto comparable=full;
            comparable.erase("moduleInputs");
            if(comparable!=base)return {};
            const auto selected=match_for(id,full,routes_[static_cast<unsigned>(Route::scan)]);
            if(selected && selected->proof.contains("moduleScan")) {
                auto scan=selected->proof.at("moduleScan");
                count(offers_);
                return scan;
            }
        }catch(const std::exception&){}
        return {};
    }
    bool has_prior(const string& id)const {return prior_.contains(id);}
    std::optional<NativeIncrementalHit> match(const string& id,const Json& action)const {
        return match_for(id,action,route(id,action));
    }
private:
    std::optional<NativeIncrementalHit> match_for(const string& id,const Json& action,Validation& stats)const {
        count(work_.matchRequests);
        if(!prior_.contains(id))return miss(stats,Miss::missingAction);
        try {
            const auto& entry=prior_.at(id);
            if(!entry.is_object()||entry.size()!=5||!entry.at("absent").is_array()||
               !entry.at("outputs").is_object()||entry.at("outputs").empty()||
               entry.at("outputs").size()>16)return miss(stats,Miss::invalidEntry);
            if(entry.at("action")!=action)return miss(stats,action_difference(entry.at("action"),action));
            const auto absent_paths=entry.at("absent").get<Strings>();
            const bool sidecar=compact(action);
            if(sidecar) {
                if(entry.at("inputs")!=Json::array() || !absent_paths.empty() ||
                   !bound_sidecars(entry.at("proof"),entry.at("outputs")))return miss(stats,Miss::sidecarBinding);
            } else {
                if(!proof_inputs(entry.at("proof"),action,entry.at("inputs"),absent_paths))return miss(stats,Miss::inlineProof);
                const auto checked=checked_inputs(entry.at("inputs"),absent_paths);
                if(checked!=Miss::ok)return miss(stats,checked);
            }
            NativeIncrementalHit hit;
            string dependency_data;
            for(const auto& [role,identity]:entry.at("outputs").items()) {
                if(!native_incremental_input_identity(identity))return miss(stats,Miss::outputShape,role);
                const auto file=path(identity.at("path").get<string>());
                if(!allowed_output(file))return miss(stats,Miss::outputPath,role);
                if(!physical_role(role,file))return miss(stats,Miss::outputRole,role);
                count(work_.outputReadAttempts);
                const auto actual=native_incremental_content(file,sidecar&&role=="dependencies"?&dependency_data:nullptr);
                if(!actual)return miss(stats,Miss::outputRead,role);
                count(work_.outputReadBytes,actual->at("bytes").get<uint64_t>());
                if(*actual!=identity)return miss(stats,Miss::outputIdentity,role);
                hit.outputs.emplace(role,file);
            }
            bool projected=false;
            if(sidecar) {
                count(work_.dependencyProofReads);
                // bound_sidecars already tied the expected physical identity
                // above to dependencySha256. Parsing performs no second open.
                if(dependency_data.empty())return miss(stats,Miss::dependencyReport);
                count(work_.dependencyProofBytes,dependency_data.size());
                const auto& source=action.at("source").get_ref<const string&>();
                const auto edition=action.at("edition").get<int>();
                if(auto projection=native_dependency_detail::Reader(dependency_data).read(source,edition)) {
                    count(work_.projectedProofs);
                    const auto checked=observe_projection(*projection);
                    if(checked!=Miss::ok)return miss(stats,checked);
                    hit.verified.emplace();
                    hit.verified->report=std::move(projection->report);
                    hit.verified->cacheable=true;
                    projected=true;
                } else {
                    hit.verified=native_tu_dependency_report(dependency_data,path(source),edition);
                    if(!hit.verified)return miss(stats,Miss::dependencyReport);
                    if(!hit.verified->cacheable)return miss(stats,Miss::notCacheable);
                    const auto checked=observe_report(*hit.verified);
                    if(checked!=Miss::ok)return miss(stats,checked);
                }
                const auto& object=hit.outputs.at("object");
                const auto staged=artifact_parent_/(".pending-"+object.parent_path().filename().string())/object.filename();
                const auto raw=path(hit.verified->report.at("object").get<string>());
                if((raw!=object && raw!=staged) || !native_tu_dependency_object_matches(hit.verified->report,
                   raw,entry.at("outputs").at("object").at("bytes").get<uint64_t>(),"ordinary-native"))
                    return miss(stats,Miss::objectBinding);
            } else if(!proof_material(entry.at("proof"),action,hit.outputs,entry.at("outputs")))return miss(stats,Miss::physicalProof);
            hit.proof=entry.at("proof");hit.record=entry;
            if(projected)count(stats.projection);
            else if(sidecar)count(stats.document);
            else if(hit.proof.contains("dependencyFacts"))count(stats.embeddedProof);
            else count(stats.outputsOnly);
            count(work_.matchHits);
            return hit;
        }catch(const std::exception&){return miss(stats,Miss::invalidEntry);}
    }
public:
    bool record(const string& id,const Json& action,const Json& observed_inputs,const Strings& absent_paths,
                const std::map<string,Path>& final_outputs,const Json& proof) {
        count(work_.recordRequests);
        auto& stats=route(id,action);
        count(stats.requested);
        try {
            if(id.empty()||id.size()>4096||final_outputs.empty()||final_outputs.size()>16)return false;
            const bool sidecar=compact(action);
            if(sidecar) {
                if(observed_inputs!=Json::array() || !absent_paths.empty() || !action.contains("source") ||
                   !action.contains("edition") || !proof.value("cacheable",false))return false;
            } else if(!proof_inputs(proof,action,observed_inputs,absent_paths)||
                      !inputs_current(observed_inputs,absent_paths))return false;
            Json outputs=Json::object();
            for(const auto& [role,file]:final_outputs) {
                if(!allowed_output(file)||!physical_role(role,file))return false;
                count(work_.outputReadAttempts);
                auto identity=native_incremental_content(file);
                if(identity)count(work_.outputReadBytes,identity->at("bytes").get<uint64_t>());
                if(!identity||identity->at("bytes")==0)return false;
                outputs[role]=std::move(*identity);
            }
            if(sidecar) {
                if(!bound_sidecars(proof,outputs))return false;
            } else if(!proof_material(proof,action,final_outputs,outputs))return false;
            std::scoped_lock held(mutex_);
            if(!next_.contains(id)&&next_.size()>=native_incremental_action_limit)return false;
            next_[id]={{"action",action},{"inputs",observed_inputs},{"absent",absent_paths},
                       {"outputs",std::move(outputs)},{"proof",proof}};
            count(work_.recordsStored);
            count(stats.stored);
            for(const auto& file:final_outputs)stored_.observe(file.first);
            return true;
        }catch(const std::exception&){return false;}
    }
    void remember(const string& id,const NativeIncrementalHit& hit) {
        std::scoped_lock held(mutex_);
        // Only an observation from this cache's actual matched previous
        // record may flow into the next successful receipt.
        if(prior_.contains(id)&&prior_.at(id)==hit.record&&
           (next_.contains(id)||next_.size()<native_incremental_action_limit)) {
            next_[id]=hit.record;
            if(hit.record.contains("action"))count(route(id,hit.record.at("action")).retained);
            for(const auto& file:hit.outputs)retained_.observe(file.first);
        }
    }
    Json work()const {
        const auto read=[](const std::atomic<uint64_t>& v){return v.load(std::memory_order_relaxed);};
        return {{"scope","native-incremental-cache-validation-v1"},
                {"matchRequests",read(work_.matchRequests)},{"matchHits",read(work_.matchHits)},
                {"inputReadAttempts",read(work_.inputReadAttempts)},{"inputReadBytes",read(work_.inputReadBytes)},
                {"absentProbes",read(work_.absentProbes)},{"outputReadAttempts",read(work_.outputReadAttempts)},
                {"outputReadBytes",read(work_.outputReadBytes)},{"dependencyProofReads",read(work_.dependencyProofReads)},
                {"dependencyProofBytes",read(work_.dependencyProofBytes)},{"projectedProofs",read(work_.projectedProofs)},
                {"recordRequests",read(work_.recordRequests)},
                {"recordsStored",read(work_.recordsStored)},{"commitRequests",read(work_.commitRequests)},
                {"receiptWrites",read(work_.receiptWrites)},{"unchangedReceipts",read(work_.unchangedReceipts)}};
    }
    // Read after the workers join. Keep cacheWork v1 byte/schema compatible.
    // These counters never grant a hit or participate in the receipt.
    Json validation_work()const {
        std::scoped_lock lock(observations_mutex_);
        const auto read=[](const std::atomic<uint64_t>& v){return v.load(std::memory_order_relaxed);};
        const char* names[]={"ok","missingAction","invalidEntry","actionChanged","moduleInputs","sidecarBinding",
            "inlineProof","inputShape","inputPath","inputRead","inputIdentity","inputContent","changedProbe",
            "conflictingProbe","outputShape","outputPath","outputRole","outputRead","outputIdentity",
            "dependencyReport","notCacheable","objectBinding","physicalProof"};
        const char* paths[]={"moduleScan","unit","archive","link","other"};
        static_assert(sizeof(names)/sizeof(names[0])==static_cast<unsigned>(Miss::last));
        static_assert(sizeof(paths)/sizeof(paths[0])==static_cast<unsigned>(Route::last));
        Json routes=Json::object();
        for(unsigned n=0;n<static_cast<unsigned>(Route::last);++n) {
            const auto& row=routes_[n];
            Json misses=Json::object();
            for(unsigned i=1;i<static_cast<unsigned>(Miss::last);++i) {
                const auto value=read(row.misses[i]);
                if(value)misses[names[i]]=value;
            }
            routes[paths[n]]={{"hits",{{"projection",read(row.projection)},{"document",read(row.document)},
                {"embeddedProof",read(row.embeddedProof)},{"outputsOnly",read(row.outputsOnly)}}},
                {"misses",std::move(misses)},{"retained",read(row.retained)},
                {"recordRequests",read(row.requested)},{"recordsStored",read(row.stored)}};
        }
        return {{"schema","cx.native-cache-validation.v1"},{"reusable",false},{"receiptState",receipt_state_},
            {"matchRequests",read(work_.matchRequests)},{"matchHits",read(work_.matchHits)},
            {"routes",std::move(routes)},{"scanRequests",read(scans_)},{"scanOffers",read(offers_)},
            {"freshReports",read(fresh_reports_)},
            {"materials",{{"invalid",invalid_.data()},{"retained",retained_.data()},{"stored",stored_.data()}}},
            {"observations",{{"freshInputs",shared_.freshInputs},{"freshAbsent",shared_.freshAbsent},
                {"repeatInputs",shared_.repeatInputs},{"repeatAbsent",shared_.repeatAbsent},
                {"indexHits",observations_.index_hits}}},
            {"barriers",{{"started",shared_.barriers},{"completed",shared_.completed},
                {"inputChecks",shared_.barrierInputs},{"absenceChecks",shared_.barrierAbsent}}}};
    }
    void append_work(Json& incremental)const {
        incremental["cacheWork"]=work();
        incremental["cacheValidation"]=validation_work();
    }
    bool commit() {
        count(work_.commitRequests);
        try {
            if(!writable_)return false;
            const auto parent=receipt_.parent_path();
            std::error_code error;
            if(fs::weakly_canonical(parent,error)!=parent||error)return false;
            if(initial_) {const auto current=bytes(receipt_);if(!current||*current!=*initial_)return false;}
            else if(!native_dag_absent(receipt_))return false;
            const Json document={{"schema","cx-native-incremental/1"},{"context",context_},{"actions",next_}};
            const auto encoded=document.dump()+"\n";
            if(encoded.size()>native_incremental_receipt_limit)return false;
            if(initial_&&*initial_==encoded){count(work_.unchangedReceipts);return true;}
            write(receipt_,encoded); // existing atomic local writer.
            count(work_.receiptWrites);
            return true;
        }catch(const std::exception&){return false;}
    }
};
} // namespace cx
