// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_incremental_cache.hpp"
#include "codec.hpp"
#include <string_view>

namespace cx {

struct NativeOrdinaryImport {
    string name;
    Path bmi;
    bool reexport=false;
};

inline bool native_ordinary_module_capability(const Json& sdk) {
    try {
        return sdk.at("capabilities").at("ordinaryModuleScope")=="native-ordinary-module-v1";
    } catch(const Json::exception&) {return false;}
}

namespace ordinary_module_detail {
inline void check(bool ok,const char* message) {
    if(!ok)fail("module",message);
}
inline bool name_ok(std::string_view name) {
    if(name.empty()||name.size()>4096||name.find("__")!=string::npos)return false;
    bool first=true;
    while(!name.empty()) {
        const auto dot=name.find('.');
        auto part=name.substr(0,dot);
        if(part.empty()||part.front()=='_'||part=="module"||part=="import")return false;
        bool reserved=first&&part.starts_with("std");
        for(std::size_t i=0;i<part.size();++i) {
            const auto c=part[i];
            const bool digit=c>='0'&&c<='9';
            if(!(c>='A'&&c<='Z')&&!(c>='a'&&c<='z')&&c!='_'&&(!i||!digit))return false;
            if(i>=3&&!digit)reserved=false;
        }
        if(reserved)return false;
        if(dot==string::npos)return true;
        name.remove_prefix(dot+1);
        first=false;
    }
    return false;
}
inline bool artifact_path(const Path& file) {
    if(!file.is_absolute()||file.filename().empty()||file.lexically_normal()!=file)return false;
    const auto text=u8(file);
    if(text.size()>4096)return false;
    for(unsigned char c:text)if(c<32||c==127)return false;
    return true;
}
inline void request(const string& module,const Path& bmi,const Path& facts,
                    const std::vector<NativeOrdinaryImport>& imports) {
    check(artifact_path(facts)&&imports.size()<=32,"invalid module action or facts path");
    check(module.empty()?bmi.empty()&&!imports.empty():name_ok(module)&&artifact_path(bmi)&&bmi!=facts,
          "ordinary module action needs an explicit provider or importer");
    std::set<string> names;
    std::set<Path> paths{bmi,facts};
    for(const auto& input:imports) {
        check(name_ok(input.name)&&input.name!=module&&artifact_path(input.bmi)&&
              names.insert(input.name).second&&paths.insert(input.bmi).second&&
              (!module.empty()||!input.reexport),"invalid or duplicate direct module import");
    }
}
// Only the directory owner can publish a generation. A sidecar written
// during that generation retains its exact original staging path.
inline bool same_product(const string& recorded,const Path& actual) {
    if(recorded==u8(actual))return true;
    const auto parent=actual.parent_path();
    const auto generation=parent.filename().string();
    return native_dag_leaf(generation)&&!generation.starts_with(".")&&
        recorded==u8(parent.parent_path()/(".pending-"+generation)/actual.filename());
}
inline const string& text(const Json& item) {
    return item.get_ref<const string&>();
}
inline bool number(const Json& item,std::uint64_t expected) {
    return item.is_number_unsigned()&&item.get<std::uint64_t>()==expected;
}
inline Json receipt(const Path& file) {
    constexpr unsigned limit=4*1024*1024;
    check(artifact_path(file)&&native_dag_regular_bytes(file)<=limit,"invalid module report extent");
    const auto bytes=read(file);
    auto data=native_incremental_json(bytes,limit);
    check(bool(data),"missing or malformed module report");
    return std::move(*data);
}

// Decode the checked public interface envelope independently of the JSON
// report. CX never reconstructs C++ declarations or supplies them to CXC.
struct Reader {
    std::string_view bytes;
    unsigned byte() {
        check(!bytes.empty(),"truncated ordinary module BMI");
        const auto value=static_cast<unsigned char>(bytes.front());
        bytes.remove_prefix(1);
        return value;
    }
    std::uint32_t word() {
        std::uint32_t n=0;
        for(unsigned i=0;i<4;++i)n|=std::uint32_t(byte())<<(8*i);
        return n;
    }
    string field() {
        const auto length=word();
        check(length&&length<=16384&&length<=bytes.size(),"invalid module BMI text extent");
        string value(bytes.substr(0,length));
        bytes.remove_prefix(length);
        for(unsigned char c:value)check(c>=32&&c!=127,"invalid module BMI text");
        return value;
    }
};
using Identities=std::map<string,string>;
inline void check_bmi(const Path& file,const string& name,int edition,const Json& record,
                      const std::set<string>& inputs,Identities& identities,bool own) {
    const auto extent=native_dag_regular_bytes(file);
    check(extent>=56&&extent<=4*1024*1024&&number(record.at("bmiBytes"),extent),
          "wrong ordinary BMI extent");
    const auto image=read(file);
    check(image.size()==extent&&image.starts_with("CXOBMI01")&&
          hash(image.substr(0,image.size()-32))==hex_bytes(std::string_view(image).substr(image.size()-32)),
          "invalid ordinary BMI identity or checksum");
    Reader r{std::string_view(image).substr(8,image.size()-40)};
    check(r.word()==1&&r.word()==static_cast<unsigned>(edition)&&r.word()<=1,"wrong module target or dialect");
    const auto units=r.word();
    check(units&&units<=32,"invalid ordinary module graph size");
    std::set<string> seen,needed;
    for(unsigned i=0;i<units;++i) {
        const bool last=i+1==units;
        const auto start=r.bytes;
        const auto module=r.field(),source=r.field(),digest=r.field();
        check(name_ok(module)&&!seen.contains(module)&&inputs.contains(source)&&native_incremental_digest(digest),
              "unobserved or repeated module source");
        if(last)check(module==name&&(!own||source==text(record.at("source"))),"wrong provider identity");
        const auto edges=r.word();
        check(edges<=32,"ordinary module import budget exceeded");
        if(last&&own)check(edges==record.at("imports").size(),"wrong provider edge count");
        std::set<string> direct;
        for(unsigned n=0;n<edges;++n) {
            auto imported=r.field();
            const auto reexport=r.byte();
            check(reexport<=1&&seen.contains(imported)&&direct.insert(imported).second,
                  "invalid, repeated or unordered module edge");
            needed.insert(imported);
            if(last&&own) {
                const auto& row=record.at("imports").at(n);
                check(text(row.at("name"))==imported&&row.at("reexport").get<bool>()==(reexport!=0),
                      "typed module edge differs from report");
            }
        }
        const auto count=r.word();
        check(count&&count<=16384,"invalid typed module export count");
        if(last)check(number(record.at("exportedNames"),count),"wrong module export count");
        for(unsigned n=0;n<count;++n) {
            const auto symbol=r.field(),kind=r.field(),type=r.field(),origin=r.field();
            const auto line=r.word(),column=r.word();
            check(line&&column&&inputs.contains(origin)&&
                  (kind=="type"||kind=="alias"||kind=="function"||kind=="variable"||
                   kind=="enumerator"||kind=="concept"),"invalid module export origin or kind");
            if(last&&own) {
                const auto& e=record.at("exports").at(n);
                check(e.is_object()&&e.size()==6&&text(e.at("name"))==symbol&&text(e.at("kind"))==kind&&
                      text(e.at("type"))==type&&text(e.at("file"))==origin&&
                      number(e.at("line"),line)&&number(e.at("column"),column),
                      "typed module export differs from report");
            }
        }
        const auto content=hash(string(start.substr(0,start.size()-r.bytes.size())));
        if(own) {
            check(last?!identities.contains(module):identities.contains(module)&&identities.at(module)==content,
                  "module provider graph differs from its selected imports");
        } else {
            auto entry=identities.emplace(module,content);
            check(entry.first->second==content,"conflicting ordinary module interfaces");
        }
        seen.insert(module);
    }
    check(r.bytes.empty()&&needed.size()+1==units&&(!own||identities.size()+1==units),
          "trailing or unreachable module records");
}
} // namespace ordinary_module_detail

inline void append_native_ordinary_module_args(Strings& args,const string& module,const Path& bmi,
        const Path& facts,const std::vector<NativeOrdinaryImport>& imports) {
    using namespace ordinary_module_detail;
    request(module,bmi,facts,imports);
    for(const auto& arg:args)
        check(!arg.starts_with("--module-")&&arg!="--strict"&&arg!="-fcx-safety=strict",
              "conflicting ordinary module command");
    args.emplace_back("--module-ordinary");
    if(module.empty())args.push_back("--module-import-facts="+u8(facts));
    else {
        args.push_back("--module-provider="+module);
        args.push_back("--module-bmi="+u8(bmi));
        args.push_back("--module-facts="+u8(facts));
    }
    for(const auto& input:imports)args.push_back("--module-import="+input.name+"="+u8(input.bmi));
}

inline Json verify_native_ordinary_module(const string& module,int edition,const Path& source,
        const Path& object,const Path& bmi,const Path& facts,const Path& dependencies,
        const std::vector<NativeOrdinaryImport>& imports) {
    using namespace ordinary_module_detail;
    request(module,bmi,facts,imports);
    check(source.is_absolute()&&artifact_path(object)&&artifact_path(dependencies)&&
          (edition==20||edition==23||edition==26||edition==29),"invalid ordinary module source or object");
    try {
        const auto extent=require_native_dag_object(object);
        auto result=receipt(facts);
        const auto observed=receipt(dependencies);
        const auto dep=native_tu_dependency_report(observed,source,edition);
        check(dep&&observed.at("complete")==true&&observed.at("safety")=="ordinary-native"&&
              number(observed.at("cxxEdition"),edition)&&number(observed.at("objectBytes"),extent)&&
              observed.at("object")==result.at("object"),"inconsistent ordinary module dependencies");
        check(result.size()==16&&result.at("schema")=="cxc.native-ordinary-module.v1"&&
              result.at("scope")=="native-ordinary-module-v1"&&result.at("accepted")==true&&
              result.at("validatedBmi")==true&&result.at("target")=="linux-x64"&&
              result.at("kind")==(module.empty()?"importer":"provider")&&
              number(result.at("cxxEdition"),edition)&&text(result.at("module"))==module&&
              text(result.at("source"))==u8(source)&&same_product(text(result.at("object")),object)&&
              number(result.at("objectBytes"),extent)&&result.at("exports").is_array()&&
              number(result.at("exportedNames"),result.at("exports").size())&&
              result.at("imports").is_array()&&result.at("imports").size()==imports.size(),
              "ordinary module facts do not describe this compile");
        std::set<string> inputs;
        std::map<string,const Json*> consumed;
        for(const auto& row:dep->observed_inputs) {
            const auto& pathname=text(row.at("path"));
            inputs.insert(pathname);
            consumed.emplace(pathname,&row);
        }
        Identities identities;
        std::set<string> used;
        std::uint64_t total=0;
        for(const auto& row:result.at("imports")) {
            const auto& name=text(row.at("name"));
            const auto& raw=text(row.at("bmi"));
            const NativeOrdinaryImport* selected=nullptr;
            for(const auto& input:imports)if(input.name==name)selected=&input;
            check(row.is_object()&&row.size()==5&&selected&&used.insert(name).second&&
                  row.at("reexport").get<bool>()==selected->reexport&&same_product(raw,selected->bmi)&&
                  consumed.contains(raw),"unbound or unobserved ordinary module import");
            const auto& prior=*consumed.at(raw);
            auto actual=native_incremental_content(selected->bmi);
            check(bool(actual),"missing physical ordinary module input");
            for(const auto* field:{"device","inode","bytes","digest"})
                check(actual->at(field)==prior.at(field),"imported BMI changed after compilation");
            total+=actual->at("bytes").get<std::uint64_t>();
            check(total<=8*1024*1024,"ordinary module input budget exceeded");
            check_bmi(selected->bmi,name,edition,row,inputs,identities,false);
        }
        if(module.empty()) {
            check(text(result.at("bmi")).empty()&&number(result.at("bmiBytes"),0)&&result.at("exports").empty(),
                  "ordinary importer claims a provider output");
        } else {
            check(same_product(text(result.at("bmi")),bmi),"ordinary provider BMI path differs");
            check_bmi(bmi,module,edition,result,inputs,identities,true);
        }
        return result;
    } catch(const Json::exception&) {
        fail("module","invalid ordinary module record type or missing field");
    }
}
} // namespace cx
