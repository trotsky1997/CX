// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <algorithm>
#include <filesystem>
#include <set>
#include <string>
#include <vector>
namespace cx::gnu_batch {
namespace fs=std::filesystem;
using Args=std::vector<std::string>;
struct Unit {fs::path source,object,bmi;};
enum class Result {single,compiled,retry_single};
// Permit only options without additional per-TU output paths, plugins or
// source remapping. Only the GNU driver or explicitly selected CXC GNU backend qualifies.
inline bool flags_ok(const Args& args) {
    for(size_t i=0;i<args.size();++i) {
        const auto& a=args[i];
        if(a=="-x"&&i+1<args.size()&&args[i+1]=="c++"){++i;continue;}
        if(a.starts_with("-std=")||a.starts_with("-D")||a=="-fmodules"||a=="-fmodules-ts"||
           a=="--backend=gcc"||a=="--compile-device=cpu"||
           a=="-O0"||a=="-O1"||a=="-O2"||a=="-O3"||a=="-DNDEBUG"||a=="-g1"||
           a=="-fdiagnostics-color=never"||a=="-fdiagnostics-plain-output")continue;
        return false;
    }
    return true;
}
// Only write never-before-created artifacts under this private build directory.
// Use the original working directory, absolute original source paths, and
// GNU's native multi-input -c mode (never concatenate source text).
template<class Driver>
Result compile(const fs::path& cwd, const Args& flags, const std::vector<Unit>& units,Driver driver) {
    if(units.size()<2||!flags_ok(flags)||fs::is_symlink(fs::symlink_status(cwd/"gcm.cache")))return Result::single;
    std::set<fs::path> reserved;
    std::vector<fs::path> defaults;
    Args argv=flags;argv.push_back("-c");
    for(const auto& u:units) {
        if(!u.source.is_absolute()||u.object.parent_path()!=cwd||u.bmi.parent_path()!=cwd/"gcm.cache")
            return Result::single;
        const auto tmp=cwd/(u.source.stem().string()+".o");
        for(const auto& p:{tmp,u.object,u.bmi})
            if(!reserved.insert(p).second||fs::exists(fs::symlink_status(p)))return Result::single;
        defaults.push_back(tmp);argv.push_back(u.source.string());
    }
    auto clear=[&]{for(const auto& u:units){std::error_code ec;fs::remove(u.bmi,ec);}
                   for(const auto& p:defaults){std::error_code ec;fs::remove(p,ec);}};
    // Nonempty diagnostics must be attributed with the ordinary per-TU path.
    bool ok=false;
    try {ok=driver(argv);}catch(...){clear();throw;}
    for(size_t i=0;i<units.size()&&ok;++i)
        ok=fs::is_regular_file(fs::symlink_status(defaults[i]))&&fs::is_regular_file(fs::symlink_status(units[i].bmi));
    if(!ok){clear();return Result::retry_single;}
    size_t moved=0;
    try{for(;moved<units.size();++moved)fs::rename(defaults[moved],units[moved].object);}
    catch(...){for(size_t i=0;i<moved;++i){std::error_code ec;fs::remove(units[i].object,ec);}clear();throw;}
    return Result::compiled;
}
}
