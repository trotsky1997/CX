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
inline std::optional<Json> native_incremental_content(const Path& file) {
#ifdef _WIN32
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
        const auto digest=bounded_file_hash(Path("/proc/self/fd")/std::to_string(handle.fd),extent);
        if(::fstat(handle.fd,&after)!=0||::lstat(file.c_str(),&named)!=0||!S_ISREG(named.st_mode)||
           before.st_dev!=after.st_dev||before.st_ino!=after.st_ino||before.st_size!=after.st_size||
           before.st_mtim.tv_sec!=after.st_mtim.tv_sec||before.st_mtim.tv_nsec!=after.st_mtim.tv_nsec||
           before.st_ctim.tv_sec!=after.st_ctim.tv_sec||before.st_ctim.tv_nsec!=after.st_ctim.tv_nsec||
           after.st_dev!=named.st_dev||after.st_ino!=named.st_ino||after.st_size!=named.st_size||
           after.st_mtim.tv_sec!=named.st_mtim.tv_sec||after.st_mtim.tv_nsec!=named.st_mtim.tv_nsec||
           after.st_ctim.tv_sec!=named.st_ctim.tv_sec||after.st_ctim.tv_nsec!=named.st_ctim.tv_nsec||
           fs::weakly_canonical(file,error)!=file.lexically_normal()||error)return {};
        return Json{{"path",u8(file)},{"device",uint64_t(before.st_dev)},
                    {"inode",uint64_t(before.st_ino)},{"bytes",extent},{"digest",digest}};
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
// Normalize real producer observations only. Valid incomplete / volatile
// evidence can be exposed to the caller but can never create a cache hit.
inline std::optional<NativeIncrementalDeps> native_tu_dependency_report(
        const Json& facts,const Path& source,int edition) {
    try {
        if(!facts.is_object()||facts.at("schema")!="cxc.native-tu-dependencies.v1"||
           facts.at("scope")!="native-tu-dependencies-v1"||facts.at("accepted")!=true||
           facts.at("target")!="linux-x64"||facts.at("source")!=u8(source)||
           facts.at("cxxEdition")!=edition||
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
        result.report=facts;
        result.cacheable=facts.at("cacheable")==true;
        const bool complete=facts.at("complete")==true;
        if(result.cacheable&&(!complete||facts.at("volatileTime")==true))return {};
        std::map<string,Json> consumed;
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
            auto inserted=consumed.emplace(name,identity);
            if(!inserted.second) {
                if(inserted.first->second!=identity && result.cacheable)return {};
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
        return result;
    }catch(const Json::exception&){return {};}
    catch(const std::exception&){return {};}
}
inline std::optional<NativeIncrementalDeps> native_tu_dependency_report(
        std::string_view bytes,const Path& source,int edition) {
    const auto facts=native_incremental_json(bytes,8u*1024*1024);
    return facts?native_tu_dependency_report(*facts,source,edition):std::nullopt;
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
            dependencyProofBytes{0},recordRequests{0},recordsStored{0},commitRequests{0},
            receiptWrites{0},unchangedReceipts{0};
    };
    mutable Counters work_;
    // A bootstrap graph has many hundreds of identical include lookups.
    // Keep one content observation per spelling for this invocation only.
    // Each consistency barrier below rereads the live filesystem.
    mutable std::mutex observations_mutex_;
    mutable std::map<string,Json> observations_;
    mutable std::set<string> missing_;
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
        if(fs::weakly_canonical(parent,error)!=parent||error){writable_=false;return;}
        if(native_dag_absent(receipt_))return;
        initial_=bytes(receipt_);
        if(!initial_){writable_=false;return;}
        auto document=native_incremental_json(*initial_);
        if(!document||document->size()!=3||!document->contains("schema")||document->at("schema")!="cx-native-incremental/1"||
           !document->contains("context")||document->at("context")!=context_||
           !document->contains("actions")||!document->at("actions").is_object()||
           document->at("actions").size()>native_incremental_action_limit)return;
        prior_=std::move(document->at("actions"));
    }
    bool inputs_current(const Json& observed_inputs,const Strings& absent_paths)const {
        if(!observed_inputs.is_array()||observed_inputs.size()>native_incremental_path_limit||
           absent_paths.size()>native_incremental_path_limit)return false;
        std::set<string> names;
        uint64_t total=0;
        for(const auto& row:observed_inputs) {
            if(!native_incremental_input_identity(row))return false;
            const auto& name=row.at("path").get_ref<const string&>();
            const auto extent=row.at("bytes").get<uint64_t>();
            if(extent>native_dag_generation_bytes-total||!names.insert(name).second||
               !allowed_input(path(name)))return false;
            total+=extent;
            count(work_.inputReadAttempts);
            const auto actual=native_incremental_content(path(name));
            if(actual)count(work_.inputReadBytes,actual->at("bytes").get<uint64_t>());
            if(!actual||*actual!=row)return false;
        }
        for(const auto& name:absent_paths) {
            if(!names.insert(name).second||!allowed_input(path(name)))return false;
            count(work_.absentProbes);
            if(!native_dag_absent(path(name)))return false;
        }
        return true;
    }
    // A staged BMI can be named by a compiler report retained in the
    // published generation. Resolve precisely that one rename. The original
    // device, inode, size and content must still agree, and module verification
    // additionally binds the name and semantic interface to the selected BMI.
    bool observed_file(const Json& expected)const {
        const Path raw=path(expected.at("path").get<string>());
        Path file=raw;
        const auto owner=raw.parent_path();
        const auto generation=owner.filename().string();
        if(raw.extension()==".bmi" && owner.parent_path()==artifact_parent_ &&
           generation.starts_with(".pending-") && native_dag_absent(owner)) {
            file=artifact_parent_/generation.substr(9)/raw.filename();
            if(!allowed_output(file))return false;
        }
        if(!allowed_input(file))return false;
        count(work_.inputReadAttempts);
        auto actual=native_incremental_content(file);
        if(!actual)return false;
        count(work_.inputReadBytes,actual->at("bytes").get<uint64_t>());
        actual->at("path")=u8(raw);
        return *actual==expected;
    }
    bool observe(const NativeIncrementalDeps& deps)const {
        const auto& inputs=deps.observed_inputs;
        if(!inputs.is_array() || inputs.empty() || inputs.size()>native_incremental_path_limit ||
           deps.absent_paths.size()>native_incremental_path_limit)return false;
        std::scoped_lock lock(observations_mutex_);
        // A mismatch should cause a miss, without remembering stale entries
        // from that receipt. Only verified current observations are memoized.
        for(const auto& row:inputs) {
            if(!native_incremental_input_identity(row))return false;
            const auto& name=row.at("path").get_ref<const string&>();
            if(missing_.contains(name))return false;
            const auto prior=observations_.find(name);
            if(prior!=observations_.end()) {
                if(prior->second!=row)return false;
                continue;
            }
            if(!observed_file(row))return false;
            observations_.emplace(name,row);
        }
        for(const auto& name:deps.absent_paths) {
            if(missing_.contains(name))continue;
            if(observations_.contains(name) || !allowed_input(path(name)))return false;
            count(work_.absentProbes);
            if(!native_dag_absent(path(name)))return false;
            missing_.insert(name);
        }
        return true;
    }
    void require_observations()const {
        std::scoped_lock lock(observations_mutex_);
        for(const auto& [name,row]:observations_)
            if(!observed_file(row))
                fail("incremental","Native source or include changed during build: "+name);
        for(const auto& name:missing_) {
            count(work_.absentProbes);
            if(!allowed_input(path(name))||!native_dag_absent(path(name)))
                fail("incremental","Native include search result changed during build: "+name);
        }
    }
    static bool bound_sidecars(const Json& proof,const Json& identities) {
        if(!proof.is_object() || !identities.contains("object") ||
           !identities.contains("dependencies") || !identities.contains("diagnostics") ||
           proof.contains("dependencyFacts") || proof.at("objectBytes")!=identities.at("object").at("bytes") ||
           proof.at("objectSha256")!=identities.at("object").at("digest") ||
           proof.at("dependencySha256")!=identities.at("dependencies").at("digest") ||
           proof.at("diagnosticSha256")!=identities.at("diagnostics").at("digest"))return false;
        return true;
    }
    // During module preflight the selected imports are not known yet. All
    // ordinary action arguments and the producer evidence are still checked.
    // An actual TU hit additionally compares the current direct imports.
    std::optional<Json> previous_scan(const string& id,const Json& base)const {
        if(!prior_.contains(id) || !compact(base))return {};
        try {
            const auto& full=prior_.at(id).at("action");
            auto comparable=full;
            comparable.erase("moduleInputs");
            if(comparable!=base)return {};
            const auto selected=match(id,full);
            if(selected && selected->proof.contains("moduleScan"))return selected->proof.at("moduleScan");
        }catch(const std::exception&){}
        return {};
    }
    bool has_prior(const string& id)const {return prior_.contains(id);}
    std::optional<NativeIncrementalHit> match(const string& id,const Json& action)const {
        count(work_.matchRequests);
        if(!prior_.contains(id))return {};
        try {
            const auto& entry=prior_.at(id);
            if(!entry.is_object()||entry.size()!=5||entry.at("action")!=action||
               !entry.at("absent").is_array()||!entry.at("outputs").is_object()||
               entry.at("outputs").empty()||entry.at("outputs").size()>16)return {};
            const auto absent_paths=entry.at("absent").get<Strings>();
            const bool sidecar=compact(action);
            if(sidecar) {
                if(entry.at("inputs")!=Json::array() || !absent_paths.empty() ||
                   !bound_sidecars(entry.at("proof"),entry.at("outputs")))return {};
            } else if(!proof_inputs(entry.at("proof"),action,entry.at("inputs"),absent_paths)||
                      !inputs_current(entry.at("inputs"),absent_paths))return {};
            NativeIncrementalHit hit;
            for(const auto& [role,identity]:entry.at("outputs").items()) {
                if(!native_incremental_input_identity(identity))return {};
                const auto file=path(identity.at("path").get<string>());
                if(!allowed_output(file)||!physical_role(role,file))return {};
                count(work_.outputReadAttempts);
                const auto actual=native_incremental_content(file);
                if(actual)count(work_.outputReadBytes,actual->at("bytes").get<uint64_t>());
                if(!actual||*actual!=identity)return {};
                hit.outputs.emplace(role,file);
            }
            if(sidecar) {
                count(work_.dependencyProofReads);
                const auto data=bytes(hit.outputs.at("dependencies"));
                if(!data || hash(*data)!=entry.at("proof").at("dependencySha256").get_ref<const string&>())return {};
                count(work_.dependencyProofBytes,data->size());
                hit.verified=native_tu_dependency_report(*data,path(action.at("source").get<string>()),
                                                        action.at("edition").get<int>());
                if(!hit.verified || !hit.verified->cacheable || !observe(*hit.verified))return {};
                const auto& object=hit.outputs.at("object");
                const auto staged=artifact_parent_/(".pending-"+object.parent_path().filename().string())/object.filename();
                const auto raw=path(hit.verified->report.at("object").get<string>());
                if((raw!=object && raw!=staged) || !native_tu_dependency_object_matches(hit.verified->report,
                   raw,entry.at("outputs").at("object").at("bytes").get<uint64_t>(),"ordinary-native"))return {};
            } else if(!proof_material(entry.at("proof"),action,hit.outputs,entry.at("outputs")))return {};
            hit.proof=entry.at("proof");hit.record=entry;
            count(work_.matchHits);
            return hit;
        }catch(const std::exception&){return {};}
    }
    bool record(const string& id,const Json& action,const Json& observed_inputs,const Strings& absent_paths,
                const std::map<string,Path>& final_outputs,const Json& proof) {
        count(work_.recordRequests);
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
            return true;
        }catch(const std::exception&){return false;}
    }
    void remember(const string& id,const NativeIncrementalHit& hit) {
        std::scoped_lock held(mutex_);
        // Only an observation from this cache's actual matched previous
        // record may flow into the next successful receipt.
        if(prior_.contains(id)&&prior_.at(id)==hit.record&&
           (next_.contains(id)||next_.size()<native_incremental_action_limit))next_[id]=hit.record;
    }
    Json work()const {
        const auto read=[](const std::atomic<uint64_t>& v){return v.load(std::memory_order_relaxed);};
        return {{"scope","native-incremental-cache-validation-v1"},
                {"matchRequests",read(work_.matchRequests)},{"matchHits",read(work_.matchHits)},
                {"inputReadAttempts",read(work_.inputReadAttempts)},{"inputReadBytes",read(work_.inputReadBytes)},
                {"absentProbes",read(work_.absentProbes)},{"outputReadAttempts",read(work_.outputReadAttempts)},
                {"outputReadBytes",read(work_.outputReadBytes)},{"dependencyProofReads",read(work_.dependencyProofReads)},
                {"dependencyProofBytes",read(work_.dependencyProofBytes)},{"recordRequests",read(work_.recordRequests)},
                {"recordsStored",read(work_.recordsStored)},{"commitRequests",read(work_.commitRequests)},
                {"receiptWrites",read(work_.receiptWrites)},{"unchangedReceipts",read(work_.unchangedReceipts)}};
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
