// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <expected>
#include <array>
#include <fstream>
#include <optional>
#include <set>
#include <string_view>

namespace cx {
// This layer binds an existing lock expression to one actual project
// context. It intentionally does not select a package, materialize sources,
// contact a registry, verify digests or infer a resolved dependency graph.
inline constexpr std::size_t project_lock_byte_limit=64u*1024u*1024u;
inline constexpr std::size_t project_lock_depth_limit=128;
inline constexpr std::size_t project_lock_key_limit=1u<<20;
inline constexpr std::size_t project_lock_context_limit=4096;
inline constexpr std::size_t project_lock_package_limit=65536;
inline constexpr std::size_t project_lock_edge_limit=1u<<20;
inline constexpr int project_lock_schema=2;
inline constexpr std::array<const char*,4> project_lock_edge_kinds={
    "dependencies","devDependencies","tools","privateDependencies"
};
struct ProjectLockFault {string code,message;};
template<class T> using ProjectLockResult=std::expected<T,ProjectLockFault>;
inline std::unexpected<ProjectLockFault> project_lock_error(string detail,string code="lock") {
    return std::unexpected(ProjectLockFault{std::move(code),std::move(detail)});
}
inline ProjectLockResult<Json> parse_project_lock(std::string_view bytes) {
    if(bytes.size()>project_lock_byte_limit)return project_lock_error("cx.lock exceeds its byte budget");
    struct InvalidShape {};
    std::vector<std::set<string>> object_keys;
    std::size_t keys=0;
    Json doc;
    try {
        // Use the existing real JSON parser's events to reject duplicate
        // object keys and excessive nesting, not a competing text parser.
        doc=Json::parse(bytes.begin(),bytes.end(),[&](int depth,Json::parse_event_t event,Json& value) {
            if(depth<0 || std::size_t(depth)>project_lock_depth_limit)throw InvalidShape{};
            if(event==Json::parse_event_t::object_start)object_keys.emplace_back();
            else if(event==Json::parse_event_t::object_end)object_keys.pop_back();
            else if(event==Json::parse_event_t::key) {
                if(++keys>project_lock_key_limit || object_keys.empty() ||
                   !object_keys.back().insert(value.get<string>()).second)throw InvalidShape{};
            }
            return true;
        },false);
    } catch(const InvalidShape&) {
        return project_lock_error("cx.lock has duplicate object keys or exceeds its structural budget");
    }
    if(doc.is_discarded())return project_lock_error("invalid cx.lock JSON. Refusing to replace it.");
    if(!doc.is_object() || doc.size()!=2 || !doc.contains("format") ||
       !doc.at("format").is_number_integer() || doc.at("format")!=1 ||
       !doc.contains("requests") || !doc.at("requests").is_object())
        return project_lock_error("unknown cx.lock format. Refusing to replace it.");
    if(doc.at("requests").size()>project_lock_context_limit)
        return project_lock_error("cx.lock exceeds its context budget");
    return doc;
}
inline bool lock_string(const Json& value,const char* name) {
    return value.contains(name) && value.at(name).is_string() && !value.at(name).get_ref<const string&>().empty();
}
// Validate the actual selected graph rather than rebuilding it from
// dependency request text. Private dependencies are a subset of ordinary
// dependencies; graph reachability and cycle work each examine edges once.
inline ProjectLockResult<bool> validate_project_lock_graph(const Json& packages,const Strings& roots) {
    if(!packages.is_object() || packages.empty() || packages.size()>project_lock_package_limit || roots.empty())
        return project_lock_error("invalid selected package graph extent");
    struct Vertex {std::vector<std::size_t> edges;std::size_t incoming=0;bool host=false;};
    std::map<string,std::size_t> ids;
    std::vector<Vertex> graph;
    graph.reserve(packages.size());
    std::set<std::pair<bool,string>> names;
    for(const auto& [id,row]:packages.items()) {
        if(id.empty() || !row.is_object() || !lock_string(row,"source") ||
           !row.contains("config") || !row.at("config").is_object() ||
           !lock_string(row.at("config"),"name") || !lock_string(row.at("config"),"version") ||
           !row.contains("registry") || !(row.at("registry").is_null() || row.at("registry").is_object()) ||
           !row.contains("editable") || !row.at("editable").is_boolean() ||
           !row.contains("role") || (row.at("role")!="target" && row.at("role")!="host") ||
           (row.contains("provider") && row.at("provider")!="cps") ||
           !row.contains("edges") || !row.at("edges").is_object() ||
           row.at("edges").size()!=project_lock_edge_kinds.size() ||
           row.size()!=(row.contains("provider")?7u:6u))
            return project_lock_error("invalid package record shape: "+id);
        const bool host=row.at("role")=="host";
        const bool cps=row.contains("provider");
        if(host!=id.starts_with("host:") || (cps && (!row.at("registry").is_null() || row.at("editable")!=false)) ||
           (!cps && row.at("editable")!=row.at("registry").is_null()))
            return project_lock_error("invalid package identity or role: "+id);
        if(!names.emplace(host,row.at("config").at("name").get<string>()).second)
            return project_lock_error("duplicate package identity: "+id);
        if(row.at("registry").is_object()) {
            const auto& registry=row.at("registry");
            if(!registry.contains("release") || !registry.at("release").is_object() ||
               !lock_string(registry.at("release"),"version") ||
               registry.at("release").at("version")!=row.at("config").at("version"))
                return project_lock_error("invalid selected registry version: "+id);
        }
        ids.emplace(id,graph.size());
        graph.emplace_back().host=host;
    }
    std::size_t edge_count=0;
    for(const auto& [id,row]:packages.items()) {
        const auto index=ids.at(id);
        const auto& edges=row.at("edges");
        std::set<string> deps;
        for(const char* kind:project_lock_edge_kinds) {
            if(!edges.contains(kind) || !edges.at(kind).is_array())
                return project_lock_error("invalid dependency edge category: "+id+"/"+kind);
            std::set<string> unique;
            for(const auto& target:edges.at(kind)) {
                if(++edge_count>project_lock_edge_limit)
                    return project_lock_error("cx.lock exceeds its edge budget");
                if(!target.is_string())return project_lock_error("invalid dependency edge identity: "+id);
                const auto& name=target.get_ref<const string&>();
                const auto item=ids.find(name);
                if(name.empty() || item==ids.end() || !unique.insert(name).second || name==id)
                    return project_lock_error("missing, duplicate or self dependency edge: "+id+" -> "+name);
                const auto child=item->second;
                const std::string_view category=kind;
                if((category=="tools" && !graph[child].host) ||
                   (category!="tools" && graph[child].host!=graph[index].host))
                    return project_lock_error("dependency edge role mismatch: "+id+" -> "+name);
                if(category=="dependencies")deps.insert(name);
                if(category=="privateDependencies") {
                    if(!deps.contains(name))return project_lock_error("private edge is not a dependency: "+id+" -> "+name);
                    continue; // It was already counted in the ordinary graph.
                }
                graph[index].edges.push_back(child);
                ++graph[child].incoming;
            }
        }
    }
    std::vector<bool> reached(graph.size(),false);
    std::vector<std::size_t> work;
    for(const auto& root:roots) {
        if(!ids.contains(root))return project_lock_error("missing selected root record: "+root);
        const auto i=ids.at(root);
        if(!reached[i]){reached[i]=true;work.push_back(i);}
    }
    for(std::size_t i=0;i<work.size();++i)
        for(const auto child:graph[work[i]].edges)
            if(!reached[child]){reached[child]=true;work.push_back(child);}
    if(work.size()!=graph.size())return project_lock_error("unreachable package record in selected lock graph");
    work.clear();
    for(std::size_t i=0;i<graph.size();++i)
        if(!graph[i].incoming)work.push_back(i);
    for(std::size_t i=0;i<work.size();++i)
        for(const auto child:graph[work[i]].edges)
            if(--graph[child].incoming==0)work.push_back(child);
    if(work.size()!=graph.size())return project_lock_error("dependency cycle in selected lock graph");
    return true;
}
inline ProjectLockResult<const Json*> select_project_lock(
    const Json& lock,const string& key,const Strings& roots,
    const std::map<string,string>& root_sources,bool require) {
    if(!lock.is_object() || !lock.contains("requests") || !lock.at("requests").is_object())
        return project_lock_error("invalid cx.lock request table");
    const auto& requests=lock.at("requests");
    if(!requests.contains(key)) {
        if(require)return project_lock_error("missing lock entry "+key+". Run 'cx lock' with the same selection.","locked");
        return static_cast<const Json*>(nullptr);
    }
    const auto& entry=requests.at(key);
    const auto bad=[&](const char* reason) {
        return project_lock_error("invalid cx.lock entry "+key+": "+reason);
    };
    if(!entry.is_object() || !entry.contains("schema") || !entry.at("schema").is_number_integer() ||
       entry.at("schema")!=project_lock_schema || !entry.contains("resolver") || !entry.at("resolver").is_number_integer() ||
       entry.at("resolver")!=2 || !entry.contains("manifest") || entry.at("manifest")!="toml/1.0" ||
       !entry.contains("roots") || !entry.at("roots").is_array() ||
       !entry.contains("packages") || !entry.at("packages").is_object())
        return bad("unknown request shape");
    if(entry.at("packages").empty() || entry.at("packages").size()>project_lock_package_limit)
        return bad("invalid package table extent");
    const bool package_only=entry.contains("packageOnly");
    if(package_only) {
        if(entry.at("packageOnly")!=true || entry.contains("compiler") || entry.contains("hostCompiler"))
            return bad("inconsistent package-only/compiler representation");
    } else if(!entry.contains("compiler") || !entry.at("compiler").is_object() ||
              (entry.contains("hostCompiler") && !entry.at("hostCompiler").is_object()))
        return bad("invalid compiler representation");
    if(entry.size()!=(package_only?6u:entry.contains("hostCompiler")?7u:6u))
        return bad("unknown request field");
    std::set<string> unique;
    for(const auto& item:entry.at("roots"))
        if(!item.is_string() || item.get_ref<const string&>().empty() ||
           !unique.insert(item.get<string>()).second)
            return bad("invalid or duplicate root members");
    if(entry.at("roots")!=Json(roots))
        return project_lock_error("lock entry "+key+" does not match the selected root members","locked");
    const auto& packages=entry.at("packages");
    auto graph=validate_project_lock_graph(packages,roots);
    if(!graph)return project_lock_error("invalid cx.lock entry "+key+": "+graph.error().message);
    for(const auto& root:roots) {
        if(!packages.contains(root))return bad("missing selected root record");
        const auto& row=packages.at(root);
        if(row.at("role")!="target" || !row.at("registry").is_null() || row.at("editable")!=true)
            return bad("selected root is not a local target package");
        const auto source=root_sources.find(root);
        if(require && (source==root_sources.end() || row.at("source")!=source->second))
            return project_lock_error("lock entry "+key+" binds "+root+" to a different project directory","locked");
    }
    return &entry;
}
// A bounded physical read of this project's exact regular lock, refusing any
// symlink/special file. A missing lock is distinct from malformed content.
inline std::optional<Json> read_project_lock_context(const Path& root) {
    const auto file=root/"cx.lock";
    std::error_code ec;
    const auto status=fs::symlink_status(file,ec);
    if(status.type()==fs::file_type::not_found &&
       (!ec || ec==std::errc::no_such_file_or_directory))return {};
    if(ec || !fs::is_regular_file(status))fail("lock","cx.lock must be a local regular file");
    const auto size=fs::file_size(file,ec);
    if(ec || size>project_lock_byte_limit)fail("lock","cx.lock exceeds its byte budget");
    std::ifstream in(file,std::ios::binary);
    string bytes(static_cast<std::size_t>(size),'\0');
    if(!in || !in.read(bytes.data(),static_cast<std::streamsize>(bytes.size())) ||
       in.peek()!=std::char_traits<char>::eof())
        fail("lock","cannot read exact cx.lock extent");
    auto doc=parse_project_lock(bytes);
    if(!doc)fail(doc.error().code,doc.error().message);
    return std::move(*doc);
}
} // namespace cx
