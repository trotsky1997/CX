// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <fstream>
#include <map>
#include <set>
#include <string_view>
#include <utility>
#if defined(__linux__)
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace cx {
inline constexpr std::uint64_t native_cps_file_limit=64ull*1024*1024;
inline constexpr std::uint64_t native_cps_total_limit=128ull*1024*1024;
inline constexpr std::size_t native_cps_files_limit=4096;
inline constexpr std::string_view native_cps_receipt_name=".cx-cps-install.json";

inline bool native_cps_relative(const Path& p) {
    if(p.empty()||p.is_absolute()||p.has_root_name()||p.has_root_directory())return false;
    const auto s=p.generic_string();
    if(s.size()>4096||s.find_first_of("\\:\r\n")!=string::npos||s.find('\0')!=string::npos)return false;
    for(const auto& x:p)if(x=="."||x==".."||x.empty())return false;
    return p.lexically_normal()==p;
}
inline Path native_cps_prefix_relative(const string& s) {
    if(!s.starts_with("@prefix@/"))fail("cps-material","installed material must be relocatable @prefix@ paths");
    const Path p=s.substr(9);
    if(!native_cps_relative(p))fail("cps-material","unsafe relative installed material path");
    return p;
}
inline bool native_cps_under(const Path& parent,const Path& p) {
    auto r=p.lexically_relative(parent);
    return p==parent || native_cps_relative(r);
}
inline void native_cps_regular_directory(const Path& p) {
    std::error_code e;
    if(!p.is_absolute()||p==p.root_path()||!fs::is_directory(fs::symlink_status(p,e))||e||
       fs::canonical(p,e)!=p||e)fail("cps-material","expected an explicit ordinary local directory: "+u8(p));
}
inline void native_cps_validate_file_path(const Path& root,const Path& relative) {
    if(!native_cps_relative(relative))fail("cps-material","invalid installed material relative path");
    native_cps_regular_directory(root);
    auto p=root;
    for(auto i=relative.begin();i!=relative.end();){
        p/=*i++;
        std::error_code e;const auto status=fs::symlink_status(p,e);
        if(e||(i==relative.end()?!fs::is_regular_file(status):!fs::is_directory(status)))
            fail("cps-material","missing or nonregular declared material: "+u8(p));
    }
}
#if defined(__linux__)
struct NativeCpsFd {
    int fd=-1;
    explicit NativeCpsFd(int value):fd(value){}
    NativeCpsFd(const NativeCpsFd&)=delete;
    NativeCpsFd& operator=(const NativeCpsFd&)=delete;
    ~NativeCpsFd(){if(fd>=0)::close(fd);}
};
inline int native_cps_open_dir(const Path& abs) {
    if(!abs.is_absolute())fail("cps-material","expected absolute directory");
    NativeCpsFd current(::open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC));
    if(current.fd<0)fail("cps-material","cannot open local root");
    for(const auto& segment:abs.relative_path()){
        if(segment=="."||segment==".."||segment.empty())fail("cps-material","invalid directory segment");
        int next=::openat(current.fd,segment.c_str(),O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
        if(next<0)fail("cps-material","cannot open ordinary local directory: "+u8(abs));
        ::close(current.fd);current.fd=next;
    }
    return std::exchange(current.fd,-1);
}
inline bool native_cps_same_stat(const struct stat& a,const struct stat& b) {
    return a.st_dev==b.st_dev&&a.st_ino==b.st_ino&&a.st_size==b.st_size&&
           a.st_mtim.tv_sec==b.st_mtim.tv_sec&&a.st_mtim.tv_nsec==b.st_mtim.tv_nsec;
}
#endif
inline string native_cps_read_regular(const Path& prefix,const Path& relative,std::uint64_t limit=native_cps_file_limit) {
    if(!native_cps_relative(relative))fail("cps-material","unsafe declared material relative path");
#if defined(__linux__)
    NativeCpsFd parent(native_cps_open_dir(relative.has_parent_path()?prefix/relative.parent_path():prefix));
    NativeCpsFd file(::openat(parent.fd,relative.filename().c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK));
    struct stat before{},after{};
    if(file.fd<0||::fstat(file.fd,&before)||!S_ISREG(before.st_mode)||before.st_size<0||
       static_cast<std::uint64_t>(before.st_size)>limit)
        fail("cps-material","expected bounded ordinary declared file: "+u8(prefix/relative));
    string content(static_cast<std::size_t>(before.st_size),'\0');
    for(std::size_t at=0;at<content.size();){
        auto n=::read(file.fd,content.data()+at,content.size()-at);
        if(n<=0)fail("cps-material","cannot read complete declared material");
        at+=static_cast<std::size_t>(n);
    }
    char extra;
    if(::read(file.fd,&extra,1)!=0||::fstat(file.fd,&after)||!native_cps_same_stat(before,after))
        fail("cps-material","declared material changed during read");
    return content;
#else
    (void)prefix;(void)relative;(void)limit;fail("cps-material","Native installed CPS requires Linux");
#endif
}
// Parse the bounded physical snapshot once, rejecting duplicate keys.
inline Json native_cps_parse_snapshot(const string& data) {
    const cps::Limits limits;
    if(data.size()>limits.max_bytes)fail("cps-material","installed metadata exceeds byte budget");
    std::vector<std::set<string>> keys;
    std::size_t nodes=0;
    try {
        return Json::parse(data,[&](int,Json::parse_event_t event,Json& parsed){
            using E=Json::parse_event_t;
            if(event==E::object_start||event==E::array_start||event==E::value)
                if(++nodes>limits.max_nodes)fail("cps-material","installed metadata exceeds node budget");
            if(event==E::object_start||event==E::array_start){
                if(keys.size()>=limits.max_depth)fail("cps-material","installed metadata exceeds depth budget");
                keys.emplace_back();
            }else if(event==E::key){
                if(keys.empty()||!keys.back().insert(parsed.get<string>()).second)
                    fail("cps-material","duplicate installed metadata key");
            }else if(event==E::object_end||event==E::array_end)keys.pop_back();
            return true;
        });
    }catch(const Json::exception&){fail("cps-material","invalid installed metadata JSON");}
}
inline bool native_cps_archive_valid(std::string_view bytes) {
    if(!bytes.starts_with("!<arch>\n")||bytes.size()>native_cps_file_limit)return false;
    auto number=[](std::string_view t,std::uint64_t& n){
        while(!t.empty()&&t.back()==' ')t.remove_suffix(1);
        while(!t.empty()&&t.front()==' ')t.remove_prefix(1);
        if(t.empty())return false;
        const auto r=std::from_chars(t.data(),t.data()+t.size(),n);
        return r.ec==std::errc{}&&r.ptr==t.data()+t.size();
    };
    auto elf=[](std::string_view o){
        if(o.size()<64||o.substr(0,4)!="\x7f""ELF")return false;
        auto v=[&](std::size_t p,std::size_t n){
            std::uint64_t result=0;
            for(std::size_t i=0;i<n;++i)result|=std::uint64_t(static_cast<unsigned char>(o[p+i]))<<(8*i);
            return result;
        };
        if(v(4,1)!=2||v(5,1)!=1||v(6,1)!=1||v(16,2)!=1||v(18,2)!=62||v(20,4)!=1||
           v(24,8)||v(32,8)||v(52,2)!=64||v(56,2)||v(58,2)!=64)return false;
        const auto off=v(40,8),count=v(60,2),names=v(62,2);
        if(off<64||off>o.size()||count<2||count>4096||!names||names>=count||
           count>(o.size()-off)/64)return false;
        for(std::uint64_t i=0;i<count;++i){
            const auto p=off+i*64,type=v(p+4,4),start=v(p+24,8),size=v(p+32,8);
            if((i==0&&(type||size))||(i&&type==0)||v(p+40,4)>=count||
               (type!=8&&(start>o.size()||size>o.size()-start)))return false;
        }
        return v(off+names*64+4,4)==3;
    };
    std::set<std::uint64_t> member_offsets;
    std::string_view symbols,names;
    for(std::size_t at=8;at<bytes.size();){
        if(bytes.size()-at<60||bytes.substr(at+58,2)!="\x60\n")return false;
        auto name=bytes.substr(at,16);while(!name.empty()&&name.back()==' ')name.remove_suffix(1);
        std::uint64_t n=0;if(name.empty()||!number(bytes.substr(at+48,10),n)||n>bytes.size()-at-60)return false;
        auto member=bytes.substr(at+60,static_cast<std::size_t>(n));
        if(name=="/"){
            if(!symbols.empty()||n<4)return false;
            symbols=member;
        }else if(name=="//"){
            if(!names.empty()||n==0)return false;
            names=member;
        }else{
            if(name.starts_with('/')){
                std::uint64_t index=0;
                if(!number(name.substr(1),index)||index>=names.size()||names.find("/\n",index)==std::string_view::npos)return false;
            }else if(!name.ends_with('/'))return false;
            if(!elf(member)||member_offsets.size()>=native_cps_files_limit)return false;
            member_offsets.insert(at);
        }
        const auto next=at+60+static_cast<std::size_t>(n);
        if((n&1)&&(next>=bytes.size()||bytes[next]!='\n'))return false;
        at=next+(n&1);
    }
    if(member_offsets.empty()||symbols.size()<4)return false;
    auto be=[&](std::size_t p){std::uint64_t v=0;for(std::size_t i=0;i<4;++i)v=v*256+static_cast<unsigned char>(symbols[p+i]);return v;};
    const auto count=be(0);
    if(count>(symbols.size()-4)/4)return false;
    auto p=4+count*4;
    for(std::uint64_t i=0;i<count;++i){
        if(!member_offsets.contains(be(4+i*4)))return false;
        auto end=symbols.find('\0',p);if(end==std::string_view::npos||end==p)return false;
        p=end+1;
    }
    return true;
}
struct NativeCpsMaterialPlan {
    Json descriptor;
    Json selected=Json::array();
    std::map<string,string> materials;
    Path descriptor_path;
};
inline bool native_cps_present(const Json& attrs,const char* key){
    return attrs.contains(key)&&!attrs.at(key).is_null()&&!attrs.at(key).empty();
}
inline NativeCpsMaterialPlan native_cps_material_plan(const cps::Package& package,const cps::Resolution& resolved,const Strings& requested) {
    if(!package.raw.contains("cps_path")||!package.raw.at("cps_path").is_string()||
       package.raw.contains("prefix")||resolved.selected.empty())
        fail("cps-material","Native installation requires a selected relocatable CPS package");
    if(!package.platform.contains("kernel")||!package.platform.contains("isa"))
        fail("cps-material","Native installed package needs explicit kernel and ISA metadata");
    auto platform=cps::platform_matches(package.platform,Json{{"kernel","linux"},{"isa","x86_64"}});
    if(!platform||!*platform)fail("cps-material","Native installed package must describe Linux x64");
    NativeCpsMaterialPlan result;
    result.descriptor_path=native_cps_prefix_relative(package.raw.at("cps_path").get<string>())/(package.name+".cps");
    if(!native_cps_relative(result.descriptor_path))fail("cps-material","invalid canonical installed descriptor path");
    result.descriptor=package.raw;
    result.descriptor.erase("requires");
    result.descriptor.erase("configurations");
    result.descriptor["components"]=Json::object();
    std::set<string> configs;
    std::map<string,string> chosen;
    std::set<string> valid_includes,valid_archives;
    auto add=[&](const Path& p,const string& kind){
        if(!native_cps_relative(p)||p==result.descriptor_path||p==Path(string(native_cps_receipt_name)))
            fail("cps-material","colliding installed material path");
        auto name=p.generic_string();
        auto [it,inserted]=result.materials.emplace(name,kind);
        if((!inserted&&it->second!=kind)||result.materials.size()>native_cps_files_limit)
            fail("cps-material","conflicting or excessive installed material");
    };
    for(const auto& row:resolved.selected){
        if(row.at("package")!=package.name)fail("cps-material","external CPS packages require a separate installed dependency closure");
        auto name=row.at("component").get<string>(),configuration=row.at("configuration").get<string>();
        if(!chosen.emplace(name,configuration).second)fail("cps-material","multiple configurations of one material component are unsupported");
        if(!configuration.empty())configs.insert(configuration);
        Json attrs=row.at("attributes");
        auto type=attrs.at("type").get<string>();
        if(type!="interface"&&type!="archive")fail("cps-material","Native installed CPS supports interface and static C ABI archive components only");
        for(const char* k:{"embeds","compile_flags","compile_features","link_flags","link_features","link_libraries",
                           "link_location","cpp_module_metadata","dyld_requires","x_cx_conditional_usage"})
            if(native_cps_present(attrs,k))fail("cps-material",string("unsupported Native installed CPS attribute: ")+k);
        if(type=="archive"){
            auto p=native_cps_prefix_relative(attrs.at("location").get<string>());
            if(p.extension()!=".a")fail("cps-material","Native static library must be a .a archive");
            add(p,"archive");valid_archives.insert(u8(package.prefix/p));
        }else if(native_cps_present(attrs,"location"))fail("cps-material","interface component cannot declare an artifact");
        std::set<string> includes,sets;
        auto paths=[&](const Json& value){
            if(value.is_null())return;
            if(!value.is_array())fail("cps-material","include roots must be lists");
            for(const auto& entry:value)includes.insert(native_cps_prefix_relative(entry.get<string>()).generic_string());
        };
        if(attrs.contains("includes")){
            const auto& v=attrs.at("includes");
            if(v.is_object()){
                for(const auto& [lang,values]:v.items()){
                    if(lang!="*"&&lang!="cpp"&&lang!="c")fail("cps-material","unsupported installed header language");
                    paths(values);
                }
            }else paths(v);
        }
        if(native_cps_present(attrs,"file_sets")){
            for(const auto& set:attrs.at("file_sets")){
                if(set.at("type")!="includes")fail("cps-material","only declared include file sets are installed");
                auto root=native_cps_prefix_relative(set.at("root").get<string>());
                if(!includes.contains(root.generic_string())||set.at("files").empty())
                    fail("cps-material","header file set must match a nonempty declared include root");
                sets.insert(root.generic_string());
                for(const auto& file:set.at("files")){
                    Path partial=file.get<string>();if(!native_cps_relative(partial))fail("cps-material","unsafe header file set path");
                    add(root/partial,"header");
                }
            }
        }
        if(includes!=sets)fail("cps-material","all declared selected include roots require explicit header file sets");
        for(const auto& root:includes)valid_includes.insert(u8(package.prefix/root));
        if(!configuration.empty())attrs["configurations"]={{configuration,Json::object()}};
        else attrs["configurations"]=Json::object();
        result.descriptor["components"][name]=std::move(attrs);
    }
    // A selected projection does not advertise uninstalled configurations.
    if(configs.size()>1)fail("cps-material","Native installed projection supports one selected configuration");
    if(!configs.empty())result.descriptor["configurations"]=Strings(configs.begin(),configs.end());
    Strings defaults;
    for(const auto& spelling:requested){
        auto ref=cps::parse_component(spelling);
        if(!ref||ref->package!=package.name)fail("cps-material","invalid local selected component");
        const auto roots=ref->component.empty()?package.default_components:Strings{ref->component};
        for(const auto& name:roots){
            if(!chosen.contains(name))fail("cps-material","root component absent from selected closure");
            if(std::find(defaults.begin(),defaults.end(),name)==defaults.end())defaults.push_back(name);
        }
    }
    if(defaults.empty())fail("cps-material","no selected root components");
    result.descriptor["default_components"]=defaults;
    for(const auto& [name,config]:chosen)result.selected.push_back({{"component",name},{"configuration",config}});
    const auto& u=resolved.usage;
    if(!u.embeds.empty()||!u.compile_flags.empty()||!u.compile_features.empty()||
       !u.link_flags.empty()||!u.link_features.empty()||!u.runtime_files.empty()||
       !u.tools.empty()||!u.module_metadata.empty())
        fail("cps-material","unsupported Native installed package usage");
    for(const auto& x:u.includes)if(!valid_includes.contains(x))fail("cps-material","undeclared include usage");
    for(const auto& x:u.link_libraries)if(!valid_archives.contains(x))fail("cps-material","undeclared static archive usage");
    for(const auto& definition:u.definitions){
        const auto equal=definition.find('=');const auto name=definition.substr(0,equal);
        if(name.empty()||!((name.front()>='A'&&name.front()<='Z')||(name.front()>='a'&&name.front()<='z')||name.front()=='_')||
           definition.find_first_of("\r\n")!=string::npos||definition.find('\0')!=string::npos)
            fail("cps-material","invalid installed macro definition");
        for(char c:name)if(!((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'))
            fail("cps-material","invalid installed macro definition name");
    }
    for(const auto& x:u.link_languages)if(x!="c")fail("cps-material","only C ABI static archive link language is supported");
    auto exported=cps::export_package(result.descriptor);
    if(!exported)fail(exported.error().code,exported.error().message);
    result.descriptor=std::move(*exported);
    // Reject file-directory collisions before touching the destination.
    std::set<Path> all{result.descriptor_path,Path(string(native_cps_receipt_name))};
    for(const auto& [p,k]:result.materials)all.insert(Path(p));
    for(const auto& p:all)for(auto parent=p.parent_path();!parent.empty();parent=parent.parent_path())
        if(all.contains(parent))fail("cps-material","installed file/directory path collision");
    return result;
}
} // namespace cx

