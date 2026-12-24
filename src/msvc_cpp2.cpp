// SPDX-License-Identifier: Apache-2.0
#include "msvc_cpp2.hpp"
#include <algorithm>
#include <charconv>
#include <cctype>
#include <climits>
#include <functional>
#include <set>

namespace cx::msvc {
namespace {
Path absolute(const Path& base, const string& value) {
    const auto file = path(value);
    return (file.is_absolute() ? file : base/file).lexically_normal();
}
template<class F> void units(const Json& input, F&& operation) {
    for (const auto& unit : input.value("units", Json::array())) operation(unit);
    if (input.contains("graph"))
        for (const auto& package : input.at("graph").at("packages"))
            for (const auto& unit : package.value("units", Json::array())) operation(unit);
}
bool text(const string& value) { return !value.empty() && value.find_first_of("\0\r\n", 0, 3) == string::npos; }
bool cpp2(const Json& unit) { return unit.contains("cpp2Frontend"); }
void boundary(const Json& unit) {
    if (!unit.at("cpp2Frontend").is_object() || unit.value("language", string("c++")) != "c++" ||
        path(unit.at("source").get<string>()).extension() != ".cpp2")
        fail("msvc_cpp2", "a Cpp2 frontend request requires a .cpp2 C++ translation unit");
    if (!unit.at("standard").is_number_integer() ||
        (unit.at("standard") != Json(20) && unit.at("standard") != Json(23)))
        fail("msvc_cpp2_language", "the initial MSVC Cpp2 path supports package cpp=20 or cpp=23");
    if (unit.contains("pch") || unit.contains("module") || unit.contains("headerUnit") || unit.contains("forceIncludes"))
        fail("msvc_cpp2_combination", "MSVC Cpp2 does not yet combine with PCH, modules, header units or force includes");
    if (unit.value("exceptions", string("sc")) != "sc" && unit.value("exceptions", string("sc")) != "none")
        fail("msvc_cpp2_combination", "MSVC Cpp2 supports synchronous C++ exceptions or exceptions=none");
    const auto& config = unit.at("cpp2Frontend").at("configuration");
    if (config.value("safety", Json::object()).value("mode", string("strict")) != "strict")
        fail("msvc_cpp2_safety", "MSVC Cpp2 requires a Strict CXC precondition; legacy and verified are not substituted");
}
void array_values(const Json& unit, const char* field, const std::function<void(const string&)>& append) {
    const auto values = unit.value(field, Json::array());
    if (!values.is_array()) fail("msvc_cpp2_arguments", string(field)+" must be an array");
    for (const auto& value : values) {
        if (!value.is_string() || !text(value.get_ref<const string&>()))
            fail("msvc_cpp2_arguments", string(field)+" contains an invalid argument");
        append(value.get_ref<const string&>());
    }
}
bool location_line(const Json& value, unsigned& result) {
    if (value.is_number_unsigned()) {
        const auto number=value.get<std::uint64_t>();
        if (number==0 || number>UINT_MAX) return false;
        result=static_cast<unsigned>(number); return true;
    }
    if (value.is_number_integer()) {
        const auto number=value.get<std::int64_t>();
        if (number<=0 || static_cast<std::uint64_t>(number)>UINT_MAX) return false;
        result=static_cast<unsigned>(number); return true;
    }
    if (!value.is_string()) return false;
    const auto& raw=value.get_ref<const string&>();
    const auto parsed=std::from_chars(raw.data(),raw.data()+raw.size(),result);
    return parsed.ec==std::errc{} && parsed.ptr==raw.data()+raw.size() && result!=0;
}
const Cpp2SourceMap* mapping(const Cpp2Translations& translations, const Path& file) {
    for (const auto& translation : translations) {
        const auto found=translation->locations.find(file);
        if (found!=translation->locations.end()) return &found->second;
#ifdef _WIN32
        const auto spelling=u8(file);
        for (const auto& [generated, source_map] : translation->locations) {
            const auto candidate=u8(generated);
            if (candidate.size()==spelling.size() && std::equal(candidate.begin(),candidate.end(),spelling.begin(),
                [](unsigned char a,unsigned char b){ return std::tolower(a)==std::tolower(b); })) return &source_map;
        }
#endif
    }
    return nullptr;
}
void map_row(Json& row, const Cpp2Translations& translations, const Path& cwd) {
    if (!row.is_object()) return;
    const char* field=row.contains("path")?"path":row.contains("file")?"file":"source";
    if (row.contains(field) && row.at(field).is_string() && row.contains("line")) {
        unsigned line=0;
        if (location_line(row.at("line"),line)) {
            const auto* source_map=mapping(translations,absolute(cwd,row.at(field).get<string>()));
            if (source_map) {
                const auto original=source_map->lines.find(line);
                if (original!=source_map->lines.end()) {
                    Json generated{{"file",row.at(field)},{"line",row.at("line")}};
                    if (row.contains("column")) generated["column"]=row.at("column");
                    row["generatedLocation"]=std::move(generated);
                    row[field]=u8(source_map->source); row["line"]=original->second; row["column"]=1;
                    row["locationPrecision"]="line"; row["columnUnit"]="line";
                    for (const char* key : {"endLine","endColumn","excerpt","fixits","actions"}) row.erase(key);
                }
            }
        }
    }
    for (const char* field : {"location","instantiation","declaration","use","origin","invalidation"})
        if (row.contains(field)) map_row(row[field],translations,cwd);
    if (row.contains("related") && row.at("related").is_array())
        for (auto& related : row["related"]) map_row(related,translations,cwd);
}
}

bool has_cpp2_stages(const Json& input) {
    bool found=false;
    units(input,[&](const Json& unit){ found=found || cpp2(unit); });
    return found;
}
Strings cpp2_frontend_arguments(const Json& unit) {
    boundary(unit);
    Strings arguments;
    const auto directory=path(unit.at("directory").get<string>());
    array_values(unit,"defines",[&](const string& value){ arguments.push_back("-D"+value); });
    array_values(unit,"undefines",[&](const string& value){ arguments.push_back("-U"+value); });
    for (const char* field : {"includes","systemIncludes"})
        array_values(unit,field,[&](const string& value){
            arguments.push_back(string(field)=="systemIncludes"?"-isystem":"-I");
            arguments.push_back(u8(absolute(directory,value)));
        });
    if (unit.value("exceptions",string("sc"))=="none") arguments.push_back("-fno-exceptions");
    if (!unit.value("rtti",true)) arguments.push_back("-fno-rtti");
    array_values(unit,"options",[&](const string& value){
        string lower=value;
        std::transform(lower.begin(),lower.end(),lower.begin(),[](unsigned char ch){return char(std::tolower(ch));});
        if (lower!="/permissive-" && lower!="/zc:__cplusplus" && lower!="/wx" && lower!="/wx-" &&
            !(lower.size()==3 && lower.starts_with("/w") && lower[2]>='0' && lower[2]<='4'))
            fail("msvc_cpp2_arguments","the CXC Strict precondition has no mapping for MSVC option: "+value);
    });
    return arguments;
}
Json cpp2_stage_plan(const Path& root, const Json& input) {
    Json stages=Json::array();
    const auto toolchain=input.at("descriptor");
    if (toolchain.value("target",string{})!="x64")
        fail("msvc_cpp2_target","the initial MSVC Cpp2 precondition supports the x64 project profile only");
    units(input,[&](const Json& unit){
        if (!cpp2(unit)) return;
        Strings arguments;
        try { arguments=cpp2_frontend_arguments(unit); }
        catch (internal::Failure& error) {
            error.evidence["cpp2Stage"]={{"source",unit.value("source",string{})},
                {"manifest",u8(root/"cx.toml")},{"execution","not-started"}};
            throw;
        }
        if (unit.at("standard")==Json(23) && !toolchain.value("capabilities",Json::object()).value("cxx23Preview",false))
            fail("msvc_cpp2_language","C++23 Cpp2 requires the selected MSVC cxx23Preview capability");
        const auto& request=unit.at("cpp2Frontend");
        stages.push_back({{"format","cx-msvc-cpp2-stage/1"},{"kind","cpp2-translate-strict"},
            {"package",request.value("package",string{})},{"source",u8(absolute(root,unit.at("source").get<string>()))},
            {"directory",unit.at("directory")},{"standard",unit.at("standard")},{"frontendArguments",arguments},
            {"translation",{{"provider","cxc"},{"builtin",true},{"language",cpp2_language},{"execution","not-started"}}},
            {"strict",{{"provider","cxc"},{"backend","gcc"},{"mode","strict"},{"required",true},
                {"scope","local-hosted-generated-cxx-precondition"},{"msvcTargetProof",false},{"execution","not-started"}}},
            {"inputs",Json::array({unit.at("source")})},{"generatedOutputs","pending-translation"},
            {"object",unit.at("object")},{"execution","not-started"}});
    });
    return stages;
}
Strings cpp2_strict_arguments(const Json& unit, const Cpp2Translation& translation) {
    auto arguments=cpp2_frontend_arguments(unit);
    arguments.insert(arguments.begin(),"-std=c++"+std::to_string(unit.at("standard").get<int>()));
    arguments.insert(arguments.end(),{"--backend=gcc","-fcx-safety=strict","-x","c++"});
    // Match the native Cpp2 consumer: generated and source-relative quoted
    // includes stay visible; bundled frontend support remains a system include.
    arguments.insert(arguments.end(),{"-I",u8(translation.generated.parent_path()),
        "-iquote",u8(translation.source.parent_path()),"-isystem",u8(translation.include),
        "-fsyntax-only",u8(translation.generated)});
    return arguments;
}
Json cpp2_generated_unit(const Json& original, const Cpp2Translation& translation) {
    (void)cpp2_frontend_arguments(original);
    auto unit=original; unit.erase("cpp2Frontend");
    unit["source"]=u8(translation.generated);
    if (!unit.contains("includes")) unit["includes"]=Json::array();
    for (const auto& include : {translation.generated.parent_path(),translation.source.parent_path(),translation.include})
        if (!include.empty()) unit["includes"].push_back(u8(include));
    if (!unit.contains("options")) unit["options"]=Json::array();
    unit["options"].push_back("/Zc:__cplusplus");
    std::set<string> inputs{u8(translation.source),u8(translation.generated)};
    for (const auto& [file,source_map] : translation.locations) { inputs.insert(u8(file)); inputs.insert(u8(source_map.source)); }
    for (const auto& report : translation.data.value("inputs",Json::array()))
        if (report.contains("sourceMap") && report.at("sourceMap").is_string()) inputs.insert(report.at("sourceMap").get<string>());
    unit["cpp2Translation"]={{"language",cpp2_language},{"source",u8(translation.source)},
        {"generatedSource",u8(translation.generated)},{"sourceMapFormat","cx.cpp2.lines/1"},
        {"frontend",translation.data},{"inputs",inputs},
        {"strictPreconditionScope","local-hosted-generated-cxx-precondition"},{"msvcTargetProof",false}};
    return unit;
}
void map_cpp2_diagnostics(Json& diagnostics, const Cpp2Translations& translations, const Path& cwd) {
    if (diagnostics.is_array()) for (auto& row : diagnostics) map_row(row,translations,cwd);
    else if (diagnostics.is_object() && diagnostics.contains("records"))
        for (auto& row : diagnostics["records"]) map_row(row,translations,cwd);
}
Json prepare_cpp2_stages(const Path& root, const Json& input, const Options& options,
                         Json& reports, Cpp2Translations& translations) {
    if (!has_cpp2_stages(input)) return input;
    (void)cpp2_stage_plan(root,input);
    Compiler compiler("cxc",root);
    if (compiler.family!="cxc" || !compiler.has_safety || !compiler.target_root.empty() || compiler.freestanding() ||
        !compiler.triple.starts_with("x86_64"))
        fail("msvc_cpp2_strict","MSVC Cpp2 requires a local hosted x86-64 CXC with the Strict frontend");
    auto prepared=input;
    Cppfront frontend(&compiler);
    auto prepare=[&](Json& unit) {
        if (!cpp2(unit)) return;
        const auto declaration=unit.at("cpp2Frontend");
        const auto cwd=absolute(root,unit.at("directory").get<string>());
        const auto source=absolute(cwd,unit.at("source").get<string>());
        const auto package=absolute(root,declaration.value("packageRoot",u8(root)));
        const auto scratch=absolute(root,declaration.at("outputDirectory").get<string>());
        Json row{{"package",declaration.value("package",string{})},{"source",u8(source)},
            {"execution","started"},{"scope","local-hosted-generated-cxx-precondition"},{"msvcTargetProof",false}};
        reports.push_back(row); auto& report=reports.back();
        try {
            Node node{}; node.id=declaration.value("package",string("app")); node.alias=node.id;
            node.dir=package; node.cfg=declaration.at("configuration"); node.cfg["cpp"]=unit.at("standard");
            auto flags=cpp2_frontend_arguments(unit); flags.push_back("-fcx-safety=strict");
            auto translation=frontend.translate(root,scratch,node,source,cwd,flags,options.force);
            translations.push_back(translation);
            translation->describe(report);
            const auto arguments=cpp2_strict_arguments(unit,*translation);
            report["strict"]={{"program",u8(compiler.exe)},{"arguments",arguments},{"directory",u8(cwd)},
                {"compiler",compiler.data()},{"mode","strict"},{"execution","started"}};
            const auto checked=run_process(compiler.exe,arguments,cwd);
            const auto messages=checked.err+checked.out;
            auto diagnostics=compiler_messages(messages); map_cpp2_diagnostics(diagnostics,translations,cwd);
            report["strict"]["status"]=checked.status; report["strict"]["text"]=messages;
            report["strict"]["diagnostics"]=diagnostics;
            report["strict"]["execution"]=checked.status?"failed":"completed";
            if (checked.status) {
                internal::Failure error("msvc_cpp2_strict","CXC Strict precondition of translated Cpp2 failed\n"+trim(messages));
                error.diagnostics=std::move(diagnostics); throw error;
            }
            unit=cpp2_generated_unit(unit,*translation); report["execution"]="completed";
        } catch (const internal::Failure& error) {
            report["execution"]="failed"; report["error"]={{"code",error.code},{"message",error.what()}};
            if (!error.diagnostics.empty()) report["diagnostics"]=error.diagnostics;
            throw;
        }
    };
    for (auto& unit : prepared["units"]) prepare(unit);
    if (prepared.contains("graph")) for (auto& package : prepared["graph"]["packages"])
        for (auto& unit : package["units"]) prepare(unit);
    return prepared;
}
} // namespace cx::msvc
