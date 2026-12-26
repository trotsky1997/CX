// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <algorithm>
#include <set>
#include <string_view>

namespace cx::cps {
namespace {
bool name(std::string_view v,bool qualified=false) {
    return !v.empty() && v.size()<=4096 && std::all_of(v.begin(),v.end(),[&](unsigned char c){
        return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||(qualified&&c==':');
    });
}
bool text(const Json& v,bool empty=false) {
    return v.is_string() && (empty||!v.get_ref<const string&>().empty()) &&
           v.get_ref<const string&>().find('\0')==string::npos;
}
bool recognized_type(std::string_view v) {
    return v=="archive"||v=="dylib"||v=="module"||v=="executable"||v=="interface"||v=="symbolic"||v=="jar";
}
bool path_spelling(const Json& value,bool partial=false) {
    if(!text(value))return false;
    const auto& v=value.get_ref<const string&>();
    if(v.size()>4096||v.find("://")!=string::npos||v.find('\\')!=string::npos||v.starts_with("//"))return false;
    auto t=std::string_view(v);
    bool relative=partial;
    if(t.starts_with("@prefix@")) {
        if(partial)return false;
        if(t.size()==8)return true;
        if(t[8]!='/')return false;
        t.remove_prefix(9);relative=true;
    }
    const Path p{string(t)};
    if(t.empty()||(relative?(p.is_absolute()||p.has_root_name()):!p.is_absolute()))return false;
    for(const auto& piece:p.relative_path()) if(piece==".."||piece=="."||piece.empty())return false;
    return true;
}
template<class Pred> bool list(const Json& v,Pred good) {
    return v.is_array() && std::all_of(v.begin(),v.end(),good);
}
bool list_text(const Json& v) {return list(v,[](const Json& x){return text(x);});}
bool identity_list(const Json& v,bool qualified=true) {
    std::set<string> seen;
    return list(v,[&](const Json& x){return text(x)&&name(x.get_ref<const string&>(),qualified)&&seen.insert(x.get_ref<const string&>()).second;});
}
bool language_list(const Json& v,bool paths) {
    auto valid=[&](const Json& a){return list(a,[&](const Json& x){return paths?path_spelling(x):text(x);});};
    if(!v.is_object())return valid(v);
    for(const auto& [k,a]:v.items())if(!text(Json(k))||(!a.is_null()&&!valid(a)))return false;
    return true;
}
bool definitions(const Json& v) {
    if(!v.is_object())return false;
    for(const auto& [language,defs]:v.items()){
        if(!text(Json(language)))return false;
        if(defs.is_null())continue;
        if(!defs.is_object())return false;
        for(const auto& [k,a]:defs.items())if(!text(Json(k))||(!a.is_null()&&!text(a,true)))return false;
    }
    return true;
}
bool platform(const Json& v) {
    if(!v.is_object())return false;
    for(const auto& [k,a]:v.items()) {
        if(k!="isa"&&k!="kernel"&&k!="kernel_version"&&k!="c_runtime_vendor"&&k!="c_runtime_version"&&
           k!="cpp_runtime_vendor"&&k!="cpp_runtime_version"&&k!="clr_vendor"&&k!="clr_version"&&
           k!="jvm_vendor"&&k!="jvm_version")return false;
        if(!a.is_null()&&!text(a))return false;
    }
    return true;
}
bool ref_list(const Json& v,const string& owner) {
    return list(v,[&](const Json& x){
        if(!text(x))return false;
        // @@ is a lexical reference to the eventual selected configuration.
        return bool(parse_component(x.get_ref<const string&>(),owner,"S28"));
    });
}
bool filesets(const Json& v) {
    return list(v,[](const Json& x){
        if(!x.is_object()||!x.contains("type")||!x.contains("root")||!x.contains("files"))return false;
        if(x.at("type")!="includes"&&x.at("type")!="embeds")return false;
        return path_spelling(x.at("root"))&&list(x.at("files"),[](const Json& a){return path_spelling(a,true);});
    });
}
bool usage_attributes(const Json& source,const string& owner,bool conditional=false) {
    if(!source.is_object())return false;
    for(const auto& [k,v]:source.items()) {
        if(v.is_null())continue;
        if(k=="includes"||k=="embeds"||k=="compile_flags") {
            if(!language_list(v,k!="compile_flags"))return false;
        } else if(k=="definitions") {
            if(!definitions(v))return false;
        } else if(k=="compile_features"||k=="link_flags"||k=="link_features"||k=="link_languages") {
            if(!list_text(v))return false;
        } else if(k=="link_libraries") {
            if(!list(v,[](const Json& a){return path_spelling(a);}))return false;
        } else if(k=="requires"||k=="compile_requires"||k=="link_requires"||k=="dyld_requires") {
            if(!ref_list(v,owner))return false;
        } else if(k=="location"||k=="link_location"||k=="cpp_module_metadata") {
            if(!path_spelling(v))return false;
            if(conditional&&k!="cpp_module_metadata")return false;
        } else if(k=="file_sets") {
            if(!filesets(v))return false;
        } else if(k=="x_cx_conditional_usage"&&!conditional) {
            if(!v.is_array()||v.size()>256)return false;
            for(const auto& rule:v) {
                if(!rule.is_object()||rule.size()!=2||!rule.contains("when")||!rule.contains("usage")||
                   !rule.at("when").is_object()||!usage_attributes(rule.at("usage"),owner,true))return false;
                for(const auto& [selector,values]:rule.at("when").items()) {
                    if(selector=="platform"){if(!platform(values))return false;}
                    else if(selector=="configuration"||selector=="language"){
                        if(!text(values)&&(!values.is_array()||values.empty()||values.size()>256||!list_text(values)))return false;
                    }else return false;
                }
            }
        } else if(conditional) return false;
    }
    return true;
}
bool measure(const Json& v,const Limits& lim,ModelWork& w,std::size_t depth,std::size_t& text_bytes) {
    if(w.json_nodes>=lim.max_nodes)return false;
    ++w.json_nodes;
    auto bytes=[&](std::size_t n){if(n>lim.max_bytes-text_bytes)return false;text_bytes+=n;return true;};
    if(v.is_string())return bytes(v.get_ref<const string&>().size());
    if(v.is_structured()){
        if(depth>=lim.max_depth)return false;
        w.max_json_depth=std::max(w.max_json_depth,depth+1);
        for(auto i=v.begin();i!=v.end();++i){
            if(v.is_object()&&!bytes(i.key().size()))return false;
            if(!measure(*i,lim,w,depth+1,text_bytes))return false;
        }
    }
    return true;
}
void omit_null(Json& j){
    if(!j.is_object())return;
    for(auto i=j.begin();i!=j.end();) {
        if(i.value().is_null()&&i.key()!="definitions")i=j.erase(i);else ++i;
    }
}
Result<Package> parse_model(const Json& document,const Path& descriptor,Limits limits,bool prefix_required) {
    auto reject=[&](string code,string message)->Result<Package>{return std::unexpected(Error{std::move(code),std::move(message),descriptor});};
    if(!document.is_object())return reject("invalid_package","CPS package document must be an object");
    Package result;result.descriptor=descriptor;
    std::size_t text_bytes=0;
    if(!measure(document,limits,result.work,0,text_bytes))return reject("limit_exceeded","CPS JSON structure exceeds depth, node or byte bounds");
    try {if(document.dump().size()>limits.max_bytes)return reject("limit_exceeded","CPS normalized document exceeds byte bound");}
    catch(const std::exception&){return reject("invalid_package","CPS document cannot be serialized");}
    if(!document.contains("name")||!text(document.at("name"))||!name(document.at("name").get_ref<const string&>()))
        return reject("invalid_package","CPS package requires a portable ASCII name");
    if(!document.contains("cps_version")||!text(document.at("cps_version")))
        return reject("invalid_package","CPS package requires cps_version");
    if(document.at("cps_version")!="0.15")return reject("unsupported_schema","CPS model supports exactly schema 0.15");
    result.name=document.at("name").get<string>();result.cps_version="0.15";
    const bool has_prefix=document.contains("prefix")&&!document.at("prefix").is_null();
    const bool has_cps_path=document.contains("cps_path")&&!document.at("cps_path").is_null();
    if(has_prefix==has_cps_path)return reject("invalid_package","CPS package must specify exactly one of prefix and cps_path");
    const auto& coordinate=document.at(has_prefix?"prefix":"cps_path");
    if(!path_spelling(coordinate)||coordinate.get_ref<const string&>().starts_with("@prefix@")!=has_cps_path)
        return reject("invalid-prefix","CPS prefix must be absolute or cps_path use @prefix@ with safe local path segments");
    if(prefix_required){auto resolved=package_prefix(descriptor,document);if(!resolved)return std::unexpected(resolved.error());result.prefix=*resolved;}
    auto get_text=[&](const char* key,string& into){
        if(!document.contains(key)||document.at(key).is_null())return true;
        const auto& v=document.at(key);if(!text(v))return false;into=v.get<string>();return true;
    };
    if(!get_text("version",result.version)||!get_text("compat_version",result.compat_version)||!get_text("version_schema",result.version_schema))
        return reject("invalid_package","CPS version fields must be nonempty strings");
    for(auto& c:result.version_schema)if(c>='A'&&c<='Z')c=char(c-'A'+'a');
    if(result.version_schema!="simple"&&result.version_schema!="custom")return reject("unsupported-version-schema","CPS model supports only simple or custom version schema");
    if(!result.compat_version.empty()&&result.version.empty())return reject("invalid-compat-version","compat_version requires version");
    if(result.version_schema=="simple"&&!result.version.empty()){
        auto order=compare_version(result.compat_version.empty()?result.version:result.compat_version,result.version);
        if(!order)return reject(order.error().code,order.error().message);
        if(*order>0)return reject("invalid-compat-version","CPS compatibility version exceeds declared version");
    }
    for(auto [key,destination]:{std::pair{"default_components",&result.default_components},std::pair{"configurations",&result.configurations}}) {
        if(!document.contains(key)||document.at(key).is_null())continue;
        if(!identity_list(document.at(key)))return reject("invalid_package",string(key)+" must contain unique portable names");
        *destination=document.at(key).get<Strings>();
    }
    if(document.contains("platform")&&!document.at("platform").is_null()){
        if(!platform(document.at("platform")))return reject("invalid_package","CPS platform has unsupported field or invalid shape");
        result.platform=document.at("platform");omit_null(result.platform);
    }
    if(document.contains("requires")&&!document.at("requires").is_null()){
        const auto& req=document.at("requires");
        if(!req.is_object()||req.size()>limits.max_packages)return reject("invalid_package","CPS requires must be a bounded map");
        for(const auto& [key,v]:req.items()){
            ++result.work.requirements;
            if(!name(key)||(!v.is_object()&&!v.is_null()))return reject("invalid_package","invalid package requirement '"+key+"'");
            if(v.is_null())continue;
            if(v.contains("version")&&!v.at("version").is_null()&&!text(v.at("version")))return reject("invalid_package","invalid requirement version: "+key);
            if(v.contains("components")&&!v.at("components").is_null()&&!identity_list(v.at("components")))return reject("invalid_package","invalid required component identities: "+key);
            if(v.contains("hints")&&!v.at("hints").is_null()&&!list(v.at("hints"),[](const Json& x){return path_spelling(x);}))return reject("invalid_package","invalid requirement hints: "+key);
        }
        result.requirements=req;
    }
    if(!document.contains("components")||!document.at("components").is_object())return reject("invalid_package","CPS requires an object components map");
    const auto& components=document.at("components");
    if(components.size()>limits.max_components)return reject("limit_exceeded","CPS package exceeds maximum component count");
    for(const auto& [key,v]:components.items()){
        ++result.work.components;
        if(!name(key,true)||!v.is_object()||!v.contains("type")||!text(v.at("type")))return reject("invalid_component","invalid component identity or type: "+key);
        const auto& kind=v.at("type").get_ref<const string&>();
        if(!recognized_type(kind)){++result.work.ignored_components;continue;}
        if(!usage_attributes(v,result.name))return reject("invalid_component","invalid component usage attributes: "+key);
        Json normalized=v;omit_null(normalized);
        auto location=[](const Json& row){return row.contains("location")&&!row.at("location").is_null();};
        bool needs_location=kind!="interface"&&kind!="symbolic";
        bool base_location=location(v);
        bool any_configs=false;
        if(v.contains("configurations")&&!v.at("configurations").is_null()){
            if(!v.at("configurations").is_object())return reject("invalid_component","component configurations must be an object: "+key);
            for(const auto& [config,attrs]:v.at("configurations").items()){
                ++result.work.configurations;any_configs=true;
                if(!name(config,true)||!attrs.is_object()||attrs.contains("type")||attrs.contains("configurations")||attrs.contains("file_sets")||
                   !usage_attributes(attrs,result.name))return reject("invalid_component","invalid configuration '"+config+"' for "+key);
                if(needs_location&&((attrs.contains("location")&&!location(attrs))||(!base_location&&!location(attrs))))return reject("invalid_component","artifact configuration missing location: "+key);
            }
        }
        if(needs_location&&!base_location&&!any_configs)return reject("invalid_component","artifact component missing location: "+key);
        result.components[key]=std::move(normalized);
    }
    for(const auto& component:result.default_components)
        if(!result.components.contains(component))return reject("invalid_package","default component '"+component+"' is missing or has an unsupported type");
    result.raw=document;
    return result;
}
}
Result<Package> parse_package(const Json& doc,const Path& source,Limits l){return parse_model(doc,source,l,true);}
Result<void> validate_package_document(const Json& doc,Limits l){
    auto parsed=parse_model(doc,{},l,false);
    if(!parsed)return std::unexpected(parsed.error());
    return {};
}
} // namespace cx::cps
