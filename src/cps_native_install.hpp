// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps_native_install_profile.hpp"

namespace cx {
inline Json native_cps_install(const cps::Package& package,const cps::Resolution& resolved,
                              const Strings& requested,const Path& destination) {
#if !defined(__linux__)
    (void)package;(void)resolved;(void)requested;(void)destination;
    fail("cps-material","Native installed CPS requires Linux");
#else
    auto plan=native_cps_material_plan(package,resolved,requested);
    native_cps_regular_directory(package.prefix);
    native_cps_regular_directory(destination.parent_path());
    if(!destination.is_absolute()||destination==destination.root_path()||
       native_cps_under(package.prefix,destination)||native_cps_under(destination,package.prefix))
        fail("cps-material","installation source and managed prefix must be disjoint");
    NativeCpsFd parent(native_cps_open_dir(destination.parent_path()));
    if(::flock(parent.fd,LOCK_EX|LOCK_NB))fail("cps-material","another Native installation owns the destination parent");
    const auto descriptor_text=plan.descriptor.dump(2)+"\n";
    struct Material {string kind,bytes;bool reused=false;};
    std::map<string,Material> material;
    std::uint64_t bytes=0,compared_files=0,compared_bytes=0,copied_files=0,copied_bytes=0,reused_files=0;
    std::uint64_t metadata_files_written=0,metadata_bytes_written=0,metadata_files_reused=0;
    std::map<string,std::pair<string,std::uint64_t>> files;
    files.emplace(plan.descriptor_path.generic_string(),std::pair{string("descriptor"),std::uint64_t(descriptor_text.size())});
    for(const auto& [name,kind]:plan.materials){
        auto content=native_cps_read_regular(package.prefix,Path(name),std::min(native_cps_file_limit,native_cps_total_limit-bytes));
        if(content.empty())fail("cps-material","empty selected installed material: "+name);
        if(kind=="archive"&&!native_cps_archive_valid(content))
            fail("cps-material","declared static library is not a bounded Native x86-64 ELF object archive: "+name);
        bytes+=content.size();
        files.emplace(name,std::pair{kind,std::uint64_t(content.size())});
        material.emplace(name,Material{kind,std::move(content),false});
    }
    Json receipt_files=Json::array();
    for(const auto& [name,row]:files)receipt_files.push_back({{"path",name},{"kind",row.first},{"bytes",row.second}});
    Json receipt{{"format","cx-native-cps-install/1"},{"materialScope","native-cps-installed-v1"},
        {"target","linux-x64"},{"package",package.name},{"version",package.version},
        {"descriptor",plan.descriptor_path.generic_string()},{"selected",plan.selected},{"files",receipt_files},
        {"materialized",true},{"consumptionAllowed",true},{"bodySafety","unproved"}};
    const string receipt_text=receipt.dump(2)+"\n",receipt_name(native_cps_receipt_name);
    std::error_code ec;
    const auto destination_status=fs::symlink_status(destination,ec);
    const bool existed=fs::exists(destination_status)||fs::is_symlink(destination_status);
    if(ec&&ec!=std::errc::no_such_file_or_directory)fail("cps-material","cannot inspect destination prefix");
    std::map<string,std::pair<string,std::uint64_t>> prior_files;
    std::set<Path> prior_dirs;
    string prior_receipt_text,prior_descriptor_text,prior_descriptor_name;
    struct stat prior_root{};
    std::map<string,struct stat> compared_stats;
    auto stat_regular=[&](const Path& root,const Path& relative) {
        NativeCpsFd dir(native_cps_open_dir(relative.has_parent_path()?root/relative.parent_path():root));
        NativeCpsFd fd(::openat(dir.fd,relative.filename().c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK));
        struct stat value{};
        if(fd.fd<0||::fstat(fd.fd,&value)||!S_ISREG(value.st_mode)||value.st_nlink!=1)
            fail("cps-material","managed prefix requires individual ordinary files");
        return value;
    };
    if(existed){
        native_cps_regular_directory(destination);
        if(::fstatat(parent.fd,destination.filename().c_str(),&prior_root,AT_SYMLINK_NOFOLLOW)||!S_ISDIR(prior_root.st_mode))
            fail("cps-material","cannot identify prior managed prefix");
        prior_receipt_text=native_cps_read_regular(destination,Path(receipt_name),cps::Limits{}.max_bytes);
        const auto prior=native_cps_parse_snapshot(prior_receipt_text);
        if(!prior.is_object()||prior.size()!=11||prior.value("materialized",false)!=true||
           prior.value("consumptionAllowed",false)!=true||prior.value("bodySafety",string{})!="unproved")
            fail("cps-material","invalid prior managed installation receipt");
        if(prior.value("format",string{})!="cx-native-cps-install/1"||
           prior.value("materialScope",string{})!="native-cps-installed-v1"||
           prior.value("target",string{})!="linux-x64"||prior.value("package",string{})!=package.name||
           !prior.contains("files")||!prior.at("files").is_array()||
           prior.at("files").size()>native_cps_files_limit+1)
            fail("cps-material","destination is not a managed Native CPS prefix for this package");
        prior_descriptor_name=prior.value("descriptor",string{});
        if(!native_cps_relative(Path(prior_descriptor_name)))fail("cps-material","unsafe prior managed descriptor");
        prior_descriptor_text=native_cps_read_regular(destination,Path(prior_descriptor_name),cps::Limits{}.max_bytes);
        auto prior_package=cps::parse_package(native_cps_parse_snapshot(prior_descriptor_text),destination/prior_descriptor_name);
        if(!prior_package||prior_package->name!=package.name||prior_package->prefix!=destination||
           prior.value("version",string{})!=prior_package->version)
            fail("cps-material","prior installed descriptor does not match managed prefix");
        cps::ResolveOptions context;context.target={{"kernel","linux"},{"isa","x86_64"}};
        const Strings roots{prior_package->name};
        auto prior_resolved=cps::resolve({*prior_package},roots,context);
        if(!prior_resolved)fail("cps-material","prior installed selected graph is invalid");
        auto prior_plan=native_cps_material_plan(*prior_package,*prior_resolved,roots);
        if(prior_plan.descriptor_path.generic_string()!=prior_descriptor_name||
           prior_plan.selected!=prior.value("selected",Json::array()))
            fail("cps-material","prior receipt is not the actual projected selected graph");
        for(const auto& row:prior.at("files")){
            if(!row.is_object()||row.size()!=3||!row.contains("bytes")||!row.at("bytes").is_number_unsigned()||
               !row.contains("kind")||!row.at("kind").is_string()||
               !row.contains("path")||!row.at("path").is_string())
                fail("cps-material","invalid prior material row");
            const auto name=row.at("path").get<string>(),kind=row.at("kind").get<string>();
            const auto size=row.at("bytes").get<std::uint64_t>();
            if(!native_cps_relative(Path(name))||size>native_cps_file_limit||
               !prior_files.emplace(name,std::pair{kind,size}).second)
                fail("cps-material","unsafe or duplicate prior material row");
            if(name==prior_descriptor_name){
                if(kind!="descriptor"||size!=prior_descriptor_text.size())
                    fail("cps-material","prior descriptor material row mismatch");
            }else{
                const auto match=prior_plan.materials.find(name);
                if(match==prior_plan.materials.end()||match->second!=kind)
                    fail("cps-material","prior receipt contains undeclared material");
            }
            const auto stat=stat_regular(destination,Path(name));
            if(name==prior_descriptor_name)compared_stats.emplace(name,stat);
            if(static_cast<std::uint64_t>(stat.st_size)!=size)
                fail("cps-material","prior installed material extent changed: "+name);
            for(auto dir=Path(name).parent_path();!dir.empty();dir=dir.parent_path())prior_dirs.insert(dir);
        }
        if(prior_files.size()!=prior_plan.materials.size()+1||!prior_files.contains(prior_descriptor_name))
            fail("cps-material","prior receipt omits declared material");
        compared_stats.emplace(receipt_name,stat_regular(destination,Path(receipt_name)));
        // Verify the entire dedicated managed tree before making any change.
        // A receipt cannot authorize removing foreign files or directories.
        std::size_t seen=0;
        for(const auto& entry:fs::recursive_directory_iterator(destination)){
            if(++seen>native_cps_files_limit*4)fail("cps-material","managed prefix tree exceeds verification budget");
            const auto relative=entry.path().lexically_relative(destination);
            const auto status=entry.symlink_status();
            if(fs::is_directory(status)){
                if(!prior_dirs.contains(relative))fail("cps-material","foreign directory in managed install prefix");
            }else if(!fs::is_regular_file(status)||
                     (relative!=Path(receipt_name)&&!prior_files.contains(relative.generic_string())))
                fail("cps-material","foreign or nonregular entry in managed install prefix");
        }
        for(auto& [name,row]:material){
            const auto old=prior_files.find(name);
            if(old==prior_files.end()||old->second.first!=row.kind)continue;
            auto before=stat_regular(destination,Path(name));
            auto prior_bytes=native_cps_read_regular(destination,Path(name));
            auto after=stat_regular(destination,Path(name));
            if(!native_cps_same_stat(before,after))fail("cps-material","prior material changed during comparison");
            ++compared_files;compared_bytes+=prior_bytes.size();
            if(row.bytes==prior_bytes){row.reused=true;++reused_files;compared_stats.emplace(name,after);}
        }
    }
    const bool same=existed&&reused_files==material.size()&&prior_receipt_text==receipt_text&&
                    prior_descriptor_name==plan.descriptor_path.generic_string()&&prior_descriptor_text==descriptor_text;
    auto report=[&](string status,std::uint64_t publications){
        auto out=receipt;
        out["status"]=std::move(status);out["prefix"]=u8(destination);
        out["materialized"]=true;out["consumptionAllowed"]=true;out["bodySafety"]="unproved";
        out["work"]={{"materialFiles",material.size()},{"materialBytes",bytes},
                     {"comparedFiles",compared_files},{"comparedBytes",compared_bytes},
                     {"copiedFiles",copied_files},{"copiedBytes",copied_bytes},
                     {"reusedFiles",reused_files},{"publicationCount",publications},
                     {"metadataFilesWritten",metadata_files_written},{"metadataBytesWritten",metadata_bytes_written},
                     {"metadataFilesReused",metadata_files_reused}};
        return out;
    };
    if(same)return report("unchanged",0);
    const auto stage=destination.parent_path()/("."+destination.filename().string()+".pending-"+nonce());
    if(!fs::create_directory(stage))fail("cps-material","cannot reserve private Native CPS generation");
    bool published=false;
    try{
        fs::permissions(stage,fs::perms::owner_all,fs::perm_options::replace);
        auto put=[&](const Path& relative,const string& content){
            fs::create_directories((stage/relative).parent_path());
            std::ofstream output(stage/relative,std::ios::binary|std::ios::trunc);
            output.write(content.data(),static_cast<std::streamsize>(content.size()));
            output.close();
            if(!output)fail("cps-material","cannot write complete staged installed material");
        };
        auto reuse=[&](const Path& relative){
            fs::create_directories((stage/relative).parent_path());
            fs::create_hard_link(destination/relative,stage/relative);
            struct stat current{};
            if(::lstat((stage/relative).c_str(),&current)||!S_ISREG(current.st_mode)||
               !native_cps_same_stat(compared_stats.at(relative.generic_string()),current))
                fail("cps-material","prior material changed before reuse");
        };
        auto metadata=[&](const Path& relative,const string& content,bool unchanged){
            if(unchanged){reuse(relative);++metadata_files_reused;}
            else{put(relative,content);++metadata_files_written;metadata_bytes_written+=content.size();}
        };
        metadata(plan.descriptor_path,descriptor_text,existed&&prior_descriptor_name==plan.descriptor_path.generic_string()&&prior_descriptor_text==descriptor_text);
        metadata(Path(receipt_name),receipt_text,existed&&prior_receipt_text==receipt_text);
        for(const auto& [name,row]:material){
            if(!row.reused){put(Path(name),row.bytes);++copied_files;copied_bytes+=row.bytes.size();continue;}
            reuse(Path(name));
        }
        struct stat current{};
        if(existed){
            if(::fstatat(parent.fd,destination.filename().c_str(),&current,AT_SYMLINK_NOFOLLOW)||
               current.st_dev!=prior_root.st_dev||current.st_ino!=prior_root.st_ino)
                fail("cps-material","managed install destination changed before publication");
        }
        // RENAME_NOREPLACE for a new prefix, RENAME_EXCHANGE for an update.
        // Neither fallback to a non-atomic replacement nor a partial install
        // is authorized if this filesystem does not implement the operation.
        constexpr unsigned no_replace=1,exchange=2;
        if(::syscall(SYS_renameat2,parent.fd,stage.filename().c_str(),parent.fd,destination.filename().c_str(),
                     existed?exchange:no_replace)!=0)
            fail("cps-material","cannot atomically publish managed Native CPS prefix");
        published=true;
    }catch(...){
        if(!published){std::error_code ignored;fs::remove_all(stage,ignored);}
        throw;
    }
    auto out=report(existed?"updated":"installed",1);
    if(existed){
        // Only remove the previously verified managed files and empty dirs.
        // Never recursively delete an exchanged directory containing anything
        // unexpected, even after publication.
        bool cleaned=true;
        auto remove_owned=[&](const Path& relative,int flags){
            try{
                NativeCpsFd dir(native_cps_open_dir(relative.has_parent_path()?stage/relative.parent_path():stage));
                if(::unlinkat(dir.fd,relative.filename().c_str(),flags))cleaned=false;
            }catch(const internal::Failure&){cleaned=false;}
        };
        struct stat old{};
        if(::fstatat(parent.fd,stage.filename().c_str(),&old,AT_SYMLINK_NOFOLLOW)||
           old.st_dev!=prior_root.st_dev||old.st_ino!=prior_root.st_ino)cleaned=false;
        else{
            for(const auto& [name,row]:prior_files)remove_owned(Path(name),0);
            remove_owned(Path(receipt_name),0);
            std::vector<Path> dirs(prior_dirs.begin(),prior_dirs.end());
            std::sort(dirs.begin(),dirs.end(),[](const Path& a,const Path& b){return a.generic_string().size()>b.generic_string().size();});
            for(const auto& dir:dirs)remove_owned(dir,AT_REMOVEDIR);
            if(::unlinkat(parent.fd,stage.filename().c_str(),AT_REMOVEDIR))cleaned=false;
        }
        if(!cleaned)out["cleanupPending"]=u8(stage);
    }
    return out;
#endif
}
} // namespace cx

