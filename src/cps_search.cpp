// SPDX-License-Identifier: Apache-2.0
#include "cps_search_work.hpp"
#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <system_error>
namespace cx::cps {
namespace {
Error search_error(const string& code,const string& message,const Path& source={}) {
    return {code,message,source};
}
bool safe_name(std::string_view name) {
    if(name.empty() || name.size()>256 || name=="." || name=="..")return false;
    return std::all_of(name.begin(),name.end(),[](unsigned char c){
        return (c>='a'&&c<='z') || (c>='A'&&c<='Z') || (c>='0'&&c<='9') || c=='_' || c=='-';
    });
}
bool safe_libdir(const Path& p) {
    if(p.empty() || p.has_root_path())return false;
    for(const auto& part:p)if(!safe_name(part.string()))return false;
    return true;
}
bool absent(const std::error_code& ec) {
    return ec==std::errc::no_such_file_or_directory || ec==std::errc::not_a_directory;
}
}
Result<std::vector<Path>> find_candidates(const string& name,const SearchOptions& options,Limits limits,
                                          SearchWork& work) {
    if(!safe_name(name))
        return std::unexpected(search_error("invalid_name","CPS package name is not a portable local path component"));
    if(options.environment_paths.size()+options.prefixes.size()>limits.max_packages ||
       options.libdirs.size()>limits.max_packages)
        return std::unexpected(search_error("limit_exceeded","CPS search root limit exceeded"));
    string lower=name;
    std::transform(lower.begin(),lower.end(),lower.begin(),[](unsigned char c){return char(std::tolower(c));});
    Strings names{name};if(lower!=name)names.push_back(lower);
    std::vector<Path> dirs;
    std::set<Path> seen_dirs;
    std::map<Path,std::vector<Path>> version_cache;
    auto add=[&](const Path& p)->Result<void>{
        if(seen_dirs.insert(p).second) {
            if(dirs.size()>=limits.max_directory_entries)
                return std::unexpected(search_error("limit_exceeded","CPS search directory limit exceeded",p));
            dirs.push_back(p);
        }
        return {};
    };
    auto physical_directory=[&](const Path& p)->Result<bool>{
        if(++work.directory_probes>limits.max_directory_entries)
            return std::unexpected(search_error("limit_exceeded","CPS directory probe limit exceeded",p));
        std::error_code ec;
        const auto status=fs::symlink_status(p,ec);
        if(absent(ec))return false;
        if(ec)return std::unexpected(search_error("io_error","Unable to inspect CPS directory",p));
        if(!fs::is_directory(status))return false;
        auto canonical=fs::weakly_canonical(p,ec);
        if(ec)return std::unexpected(search_error("io_error","Unable to identify CPS directory",p));
        return canonical==p.lexically_normal();
    };
    // Read each actual version directory once; reuse its bounded local
    // enumeration across layout patterns instead of scanning twice.
    auto versions=[&](const Path& base)->Result<const std::vector<Path>*> {
        if(auto found=version_cache.find(base);found!=version_cache.end())return &found->second;
        std::vector<Path> paths;
        auto physical=physical_directory(base);
        if(!physical)return std::unexpected(physical.error());
        if(*physical) {
            std::error_code ec;
            fs::directory_iterator it(base,ec),end;
            if(ec)return std::unexpected(search_error("io_error","Unable to enumerate CPS versions",base));
            for(;it!=end;it.increment(ec)) {
                if(ec)return std::unexpected(search_error("io_error","Unable to enumerate CPS versions",base));
                if(++work.directory_entries>limits.max_directory_entries)
                    return std::unexpected(search_error("limit_exceeded","CPS version directory entry budget exceeded",base));
                const auto status=it->symlink_status(ec);
                if(ec)return std::unexpected(search_error("io_error","Unable to inspect CPS version entry",it->path()));
                if(fs::is_directory(status))paths.push_back(it->path());
            }
            if(ec)return std::unexpected(search_error("io_error","Unable to enumerate CPS versions",base));
            std::sort(paths.begin(),paths.end(),[](const auto& a,const auto& b){return a.filename().generic_string()<b.filename().generic_string();});
        }
        return &version_cache.emplace(base,std::move(paths)).first->second;
    };
    auto add_name_like=[&](const Path& root,const Path& tail)->Result<void>{
        for(const auto& spelling:names) {
            const auto base=root/path(spelling);
            if(auto ok=add(tail.empty()?base:base/tail);!ok)return std::unexpected(ok.error());
            auto found=versions(base);if(!found)return std::unexpected(found.error());
            for(const auto& v:**found)if(auto ok=add(tail.empty()?v:v/tail);!ok)return std::unexpected(ok.error());
        }
        return {};
    };
    for(const auto& root:options.environment_paths) {
        ++work.roots;const auto p=fs::absolute(root).lexically_normal();
        if(auto ok=add_name_like(p,"cps");!ok)return std::unexpected(ok.error());
        if(auto ok=add_name_like(p,Path{});!ok)return std::unexpected(ok.error());
    }
    for(const auto& root:options.prefixes) {
        ++work.roots;const auto p=fs::absolute(root).lexically_normal();
        if(options.windows) {
            if(auto ok=add_name_like(p,"cps");!ok)return std::unexpected(ok.error());
            if(auto ok=add_name_like(p/"cps",Path{});!ok)return std::unexpected(ok.error());
        }
        for(const auto& libdir:options.libdirs) {
            if(!safe_libdir(path(libdir)))
                return std::unexpected(search_error("invalid_name","CPS library directory must be local relative",p));
            if(auto ok=add_name_like(p/path(libdir)/"cps",Path{});!ok)return std::unexpected(ok.error());
        }
        if(auto ok=add_name_like(p/"share"/"cps",Path{});!ok)return std::unexpected(ok.error());
    }
    std::vector<Path> result;
    std::set<Path> seen;
    for(const auto& dir:dirs) {
        auto physical=physical_directory(dir);
        if(!physical)return std::unexpected(physical.error());
        if(!*physical)continue;
        for(const auto& spelling:names) {
            const auto candidate=dir/path(spelling+".cps");
            if(++work.candidate_probes>limits.max_directory_entries)
                return std::unexpected(search_error("limit_exceeded","CPS candidate probe limit exceeded",candidate));
            std::error_code ec;
            const auto status=fs::symlink_status(candidate,ec);
            if(absent(ec))continue;
            if(ec)return std::unexpected(search_error("io_error","Unable to inspect CPS candidate",candidate));
            if(!fs::is_regular_file(status) || !seen.insert(candidate).second)continue;
            if(result.size()>=limits.max_packages)
                return std::unexpected(search_error("limit_exceeded","CPS candidate limit exceeded",candidate));
            result.push_back(candidate);++work.candidates;
        }
    }
    return result;
}
Result<std::vector<Path>> find_candidates(const string& name,const SearchOptions& options,Limits limits) {
    SearchWork work;
    return find_candidates(name,options,limits,work);
}
} // namespace cx::cps
