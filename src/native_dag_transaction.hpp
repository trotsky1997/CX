// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "build_state.hpp"
#include <array>
#include <cstdint>
#include <fstream>
#include <mutex>
#include <set>
#include <string_view>

namespace cx {
inline constexpr std::uint64_t native_dag_object_limit=256ull*1024*1024;
// The Native compiler emits per-function sections. Accept ordinary
// ELF64 section numbers below SHN_LORESERVE. Extended numbering remains
// outside this transaction's metadata reader.
inline constexpr std::size_t native_dag_section_limit=0xfeff;
inline constexpr std::size_t native_dag_generation_files=16384;
inline constexpr std::uint64_t native_dag_generation_bytes=2ull*1024*1024*1024;

inline bool native_dag_leaf(std::string_view name) noexcept {
    if(name.empty() || name.size()>128 || name=="." || name=="..")return false;
    for(unsigned char c:name)
        if(!(c>='a'&&c<='z') && !(c>='A'&&c<='Z') && !(c>='0'&&c<='9') &&
           c!='-' && c!='_' && c!='.')return false;
    return true;
}
inline bool native_dag_absent(const Path& file) {
    std::error_code error;
    const auto status=fs::symlink_status(file,error);
    return status.type()==fs::file_type::not_found &&
           (!error || error==std::errc::no_such_file_or_directory);
}
inline std::uint64_t native_dag_regular_bytes(const Path& file) {
    std::error_code error;
    const auto status=fs::symlink_status(file,error);
    if(error || !fs::is_regular_file(status))
        fail("dag-artifact","Native DAG expected a physical regular artifact");
    const auto bytes=fs::file_size(file,error);
    if(error || bytes==0 || bytes>native_dag_object_limit)
        fail("dag-artifact","Native DAG artifact has an invalid byte extent");
    return bytes;
}
// A bounded physical ordinary object check, not a source safety proof or a
// replacement for the actual CXC linker's full decoded input/image proof.
inline std::uint64_t require_native_dag_object(const Path& file) {
    const auto bytes=native_dag_regular_bytes(file);
    std::ifstream in(file,std::ios::binary);
    constexpr std::size_t batch=256;
    std::array<unsigned char,batch*64> table;
    const auto* row=table.data();
    auto take=[&](std::size_t count) {
        if(!in.read(reinterpret_cast<char*>(table.data()),static_cast<std::streamsize>(count*64)))
            fail("dag-artifact","truncated Native ELF64 object metadata");
    };
    auto value=[&](std::size_t offset,std::size_t count) {
        std::uint64_t result=0;
        for(std::size_t i=0;i<count;++i)
            result|=std::uint64_t(row[offset+i])<<(i*8);
        return result;
    };
    take(1);
    if(row[0]!=0x7f || row[1]!='E' || row[2]!='L' || row[3]!='F' ||
       row[4]!=2 || row[5]!=1 || row[6]!=1 ||
       value(16,2)!=1 || value(18,2)!=62 || value(20,4)!=1 ||
       value(24,8)!=0 || value(32,8)!=0 ||
       value(52,2)!=64 || value(56,2)!=0 || value(58,2)!=64)
        fail("dag-artifact","Native DAG requires little-endian x86-64 ELF relocatable objects");
    const auto section_offset=value(40,8), sections=value(60,2), names=value(62,2);
    if(sections<2 || sections>native_dag_section_limit || names==0 || names>=sections ||
       section_offset<64 || section_offset>bytes || sections>(bytes-section_offset)/64)
        fail("dag-artifact","invalid Native ELF64 object section table");
    in.seekg(static_cast<std::streamoff>(section_offset));
    std::uint64_t name_bytes=0, max_name=0;
    for(std::uint64_t i=0;i<sections;++i) {
        if(i%batch==0)take(sections-i<batch?sections-i:batch);
        row=table.data()+(i%batch)*64;
        const auto name=value(0,4), type=value(4,4), offset=value(24,8), size=value(32,8);
        const auto link=value(40,4), alignment=value(48,8);
        if((i==0 && (name!=0 || type!=0 || size!=0)) ||
           (i!=0 && type==0) || link>=sections ||
           (alignment && (alignment&(alignment-1))) ||
           (type!=8 && (offset>bytes || size>bytes-offset)))
            fail("dag-artifact","invalid Native ELF64 object section extent or metadata");
        if(name>max_name)max_name=name;
        if(i==names) {
            if(type!=3 || size==0)fail("dag-artifact","invalid Native ELF64 section-name table");
            name_bytes=size;
        }
    }
    if(max_name>=name_bytes)fail("dag-artifact","invalid Native ELF64 section-name offset");
    return bytes;
}

// Workers write only direct children of one uniquely reserved attempt. The
// scheduler joins active actions before this owner can relinquish its stage.
// No old generation is read, replaced, restored, or removed.
class NativeDagTransaction {
    Path staging_,final_;
    bool committed_=false;
    mutable std::mutex declared_mutex_;
    mutable std::set<string> declared_;
    static Path project_parent(const Path& project) {
        const auto raw=artifact_root(project)/"native-dag";
        if(fs::is_symlink(raw))fail("dag-artifact","Native DAG artifact directory cannot be a symbolic link");
        return artifact(project,"native-dag","Native DAG transaction");
    }
public:
    explicit NativeDagTransaction(const Path& project)
        :NativeDagTransaction(project_parent(project),nonce()){}
    // Explicit reserved-parent form also permits a direct lifecycle unit
    // without constructing a compiler or writing into another project.
    NativeDagTransaction(const Path& parent,const string& generation) {
        if(!native_dag_leaf(generation) || generation.starts_with("."))
            fail("dag-artifact","invalid Native DAG generation name");
        std::error_code error;
        fs::create_directories(parent,error);
        if(error || !fs::is_directory(fs::symlink_status(parent,error)) || error)
            fail("dag-artifact","Native DAG artifact parent is not a physical directory");
        staging_=parent/(".pending-"+generation);
        final_=parent/generation;
        if(!native_dag_absent(final_) || !fs::create_directory(staging_,error) || error)
            fail("dag-artifact","cannot exclusively reserve Native DAG generation");
    }
    NativeDagTransaction(const NativeDagTransaction&)=delete;
    NativeDagTransaction& operator=(const NativeDagTransaction&)=delete;
    ~NativeDagTransaction() {
        if(!committed_) {
            std::error_code error;
            fs::remove_all(staging_,error);
        }
    }
    const Path& directory() const noexcept {return staging_;}
    Path product(std::string_view name) const {
        if(committed_ || !native_dag_leaf(name) || name.ends_with(".pending"))
            fail("dag-artifact","invalid Native DAG staged output name");
        std::scoped_lock held(declared_mutex_);
        if(!declared_.contains(string(name)) && declared_.size()>=native_dag_generation_files)
            fail("dag-artifact","Native DAG generation exceeds its file budget");
        declared_.emplace(name);
        return staging_/string(name);
    }
    Path published(const Path& staged) const {
        if(!committed_ || staged.parent_path()!=staging_ ||
           !declared_.contains(staged.filename().string()))
            fail("dag-artifact","invalid Native DAG publication mapping");
        return final_/staged.filename();
    }
    void commit() {
        if(committed_ || !native_dag_absent(final_))
            fail("dag-artifact","Native DAG generation already exists");
        std::scoped_lock held(declared_mutex_);
        std::size_t files=0;
        std::uint64_t bytes=0;
        for(const auto& entry:fs::directory_iterator(staging_)) {
            if(++files>native_dag_generation_files ||
               !declared_.contains(entry.path().filename().string()))
                fail("dag-artifact","invalid Native DAG staged file set");
            const auto extent=native_dag_regular_bytes(entry.path());
            if(extent>native_dag_generation_bytes-bytes)
                fail("dag-artifact","Native DAG generation exceeds its byte budget");
            bytes+=extent;
        }
        if(!files || files!=declared_.size())
            fail("dag-artifact","Native DAG generation lacks declared staged products");
        // Both names share one parent. Publication is a single directory
        // rename; no independent target can become final earlier.
        std::error_code error;
        fs::rename(staging_,final_,error);
        if(error)fail("dag-artifact","cannot publish complete Native DAG generation");
        committed_=true;
    }
};
} // namespace cx
