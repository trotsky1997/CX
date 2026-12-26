// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <algorithm>
#include <fstream>
#include <set>
#include <system_error>

namespace cx::cps {
namespace {
Error err(const Path& p,string c,string m){return {std::move(c),std::move(m),p};}
struct ParseLimit {string code,message;};
Result<Json> read_document(const Path& p,const Limits& lim,ModelWork& work,std::size_t& nodes) {
    std::error_code ec;
    if(std::filesystem::symlink_status(p,ec).type()!=std::filesystem::file_type::regular||ec)
        return std::unexpected(err(p,"io","descriptor is not a regular nonlinked file"));
    const auto size=std::filesystem::file_size(p,ec);
    if(ec)return std::unexpected(err(p,"io","cannot determine descriptor size"));
    if(work.descriptor_files>=lim.max_packages||size>lim.max_bytes-work.descriptor_bytes)
        return std::unexpected(err(p,"limit_exceeded","aggregate CPS file or byte limit exceeded"));
    std::ifstream input(p,std::ios::binary);
    if(!input)return std::unexpected(err(p,"io","cannot open descriptor"));
    string data(static_cast<std::size_t>(size),'\0');
    if(!input.read(data.data(),static_cast<std::streamsize>(data.size()))||
       input.peek()!=std::char_traits<char>::eof())
        return std::unexpected(err(p,"io","cannot read exact descriptor extent"));
    ++work.descriptor_files;work.descriptor_bytes+=data.size();
    // Reject before building a deep or over-budget DOM. Duplicate keys are
    // invalid even when their earlier value would otherwise be overwritten.
    std::vector<std::set<string>> objects;
    try {
        return Json::parse(data,[&](int depth,Json::parse_event_t event,Json& parsed){
            (void)depth;
            using E=Json::parse_event_t;
            if(event==E::object_start||event==E::array_start||event==E::value) {
                if(nodes>=lim.max_nodes)throw ParseLimit{"limit_exceeded","CPS JSON node budget exceeded"};
                ++nodes;
            }
            if(event==E::object_start||event==E::array_start) {
                if(objects.size()>=lim.max_depth)throw ParseLimit{"limit_exceeded","CPS JSON depth budget exceeded"};
                objects.emplace_back();
            } else if(event==E::key) {
                if(objects.empty()||!objects.back().insert(parsed.get<string>()).second)
                    throw ParseLimit{"invalid_package","duplicate JSON object key: "+parsed.get<string>()};
            } else if(event==E::object_end||event==E::array_end)objects.pop_back();
            return true;
        });
    }catch(const ParseLimit& e){return std::unexpected(err(p,e.code,e.message));}
    catch(const std::exception& e){return std::unexpected(err(p,"json",e.what()));}
}
bool supplemental_name(std::string_view n,std::string_view base) {
    if(!n.ends_with(".cps")||!n.starts_with(base)||n.size()<=base.size()+4)return false;
    char separator=n[base.size()];
#ifdef _WIN32
    return separator=='-'||separator=='@';
#else
    return separator=='-'||separator=='@'||separator==':';
#endif
}
}
Result<Json> load_document(const Path& path,Limits limits) {
    ModelWork work;std::size_t nodes=0;
    return read_document(path,limits,work,nodes);
}
Result<Package> load_package(const Path& descriptor,Limits limits) {
    ModelWork seen;std::size_t nodes=0;
    auto base=read_document(descriptor,limits,seen,nodes);
    if(!base)return std::unexpected(base.error());
    if(!base->is_object()||!base->contains("name")||!base->at("name").is_string()||
       !base->contains("components")||!base->at("components").is_object())
        return std::unexpected(err(descriptor,"invalid_package","CPS base descriptor requires name and components"));
    // Only .cps base inputs have implicit same-directory supplement syntax.
    // Explicit JSON descriptors are single documents.
    std::vector<Path> paths;
    if(descriptor.extension()==".cps"){
        const auto directory=descriptor.parent_path().empty()?Path("."):descriptor.parent_path();
        const auto stem=descriptor.stem().string();
        std::error_code error;
        std::filesystem::directory_iterator it(directory,error),end;
        if(error)return std::unexpected(err(descriptor,"io","cannot scan descriptor directory"));
        while(it!=end){
            if(seen.directory_entries>=limits.max_directory_entries)
                return std::unexpected(err(descriptor,"limit_exceeded","CPS descriptor directory entry bound exceeded"));
            ++seen.directory_entries;
            const auto& p=it->path();
            if(supplemental_name(p.filename().string(),stem)){
                if(paths.size()+1>=limits.max_packages)return std::unexpected(err(p,"limit_exceeded","aggregate CPS file limit exceeded"));
                paths.push_back(p);
            }
            it.increment(error);
            if(error)return std::unexpected(err(descriptor,"io","cannot scan descriptor directory"));
        }
        std::sort(paths.begin(),paths.end(),[](const Path& a,const Path& b){return a.filename().generic_string()<b.filename().generic_string();});
    }
    std::vector<std::pair<Path,Json>> supplements;
    for(const auto& path:paths){
        auto doc=read_document(path,limits,seen,nodes);
        if(!doc)return std::unexpected(doc.error());
        supplements.emplace_back(path,std::move(*doc));
    }
    Result<Package> result=std::unexpected(err(descriptor,"invalid_package","unavailable CPS model"));
    if(supplements.empty())result=parse_package(*base,descriptor,limits);
    else{
        auto merged=merge_documents(*base,supplements,limits);
        if(!merged)return std::unexpected(merged.error());
        result=parse_package(*merged,descriptor,limits);
    }
    if(result){
        result->work.descriptor_files=seen.descriptor_files;
        result->work.descriptor_bytes=seen.descriptor_bytes;
        result->work.directory_entries=seen.directory_entries;
    }
    return result;
}
} // namespace cx::cps
