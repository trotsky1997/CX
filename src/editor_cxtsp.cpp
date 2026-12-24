// SPDX-License-Identifier: Apache-2.0
#include "editor_cxtsp.hpp"
#include "editor_cxtsp_readonly.hpp"
#include "editor_current.hpp"
#include "editor_ipc.hpp"
#include "editor_tsp_snapshot_query.hpp"
#include "editor_analyzer.hpp"
#include <array>
#include <fstream>
namespace cx::editor {
namespace {
bool local(const Path& file) {
    const auto name = u8(file);
    return !name.starts_with("//") && !name.starts_with("\\\\") && name.find("://") == string::npos && name.find('\0') == string::npos;
}

}
Session cxtsp_session(const Options& options) {
    Session session; session.local_provider = true; session.native_tsp = true;
    session.root = options.protocol_directory.empty() ? fs::current_path() : fs::absolute(path(options.protocol_directory));
    if (!local(session.root)) throw RpcFault(-32602, "CXTSP requires an explicit local workspace");
    session.configuration["cxlsp"] = {{"target", options.target},
        {"profile", options.profile.empty() ? options.release ? "release" : "debug" : options.profile}};
    if (!options.protocol_facts.empty()) {
        auto file = path(options.protocol_facts);
        if (file.is_relative()) file = session.root / file;
        if (!local(file)) throw RpcFault(-32602, "CXTSP facts must be local");
        std::ifstream stream(file, std::ios::binary);
        if (!stream) throw RpcFault(-32602, "Cannot open explicit CXTSP facts");
        string bytes; std::array<char, 8192> buffer{};
        while (stream) {
            stream.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
            const auto size = static_cast<std::size_t>(stream.gcount());
            if (size > 16u * 1024u * 1024u - bytes.size()) throw RpcFault(-32602, "CXTSP facts exceed 16 MiB");
            bytes.append(buffer.data(), size);
        }
        if (!stream.eof()) throw RpcFault(-32602, "Cannot finish reading explicit CXTSP facts");
        auto report = Json::parse(bytes);
        if (report.value("format", string{}) == "cx-python-type-records/1" || report.value("language", string{}) == "python")
            throw RpcFault(-32602, "Use the explicit python-facts compatibility provider for Python reports");
        session.provider_facts = normalize_facts(report);
        for (const auto& document : session.provider_facts.at("documents"))
            if (document.value("language", string{}) == "python") throw RpcFault(-32602, "CXTSP serves C++ and Cpp2; use explicit Python compatibility");
        session.facts = session.provider_facts;
        session.snapshot = session.provider_facts.value("snapshot", std::uint64_t{0});
    }
    return session;
}
Json cxtsp_capabilities(const Session& session) {
    Json result{{"textDocumentSync", {{"openClose", true}, {"change", 2}, {"save", true}}},
        {"workspace", {{"workspaceFolders", {{"supported", true}, {"changeNotifications", true}}}}},
        {"experimental", {{"cx", {{"provider", "cxtsp"}, {"languages", Json::array({"cpp", "cpp2"})},
            {"typeRepresentation", "cx.native-type/1"}, {"binding", "exact-current-buffer-version-snapshot"},
            {"snapshot", session.snapshot}, {"cpp2SourceMaps", "explicit-exact-current-buffers"},
            {"automaticCompilerExecution", false}, {"nativeModuleEmitter", false},
            {"projectFacts", {{"load", true}, {"explicitRefresh", true}, {"requiresRecordedContext", true}, {"refreshRequiresProjectOptIn", true}}},
            {"analyzer", {{"engine", "CxAanalyzer"}, {"enabled", analyzer_enabled(session)}, {"readOnly", true}}},
            {"methods", Json::array({"typeServer/getSupportedProtocolVersion", "typeServer/getSnapshot", "typeServer/getComputedType", "typeServer/getDeclaredType",
                "typeServer/getExpectedType", "cx/typeSnapshot", "cx/typeSnapshot/acquire", "cx/typeSnapshot/get", "cx/typeSnapshot/release", "cx/typeOccurrences", "cx/nativeConstraints", "cx/nativeModuleFacts", "cx/updateCxcFacts",
                "cx/updateFacts", "cx/projectContext", "cx/selectProjectContext", "cx/analyze", "cx/analyzerQuery", "cx/analyzerCapabilities",
                "cx/loadProjectFacts", "cx/refreshProjectFacts", "cx/nativeTypeGraph","cx/nativeTypeUses","cx/nativeCallableSignature", "cx/nativeTypeDecomposition", "cx/nativeTypeAliasChain", "cx/nativeOverloadSet", "cx/nativeConversion", "cx/nativeToolchainContext", "cx/cpp2TypeOccurrences", "cx/analyzerWorkspaceDiagnostics", "cx/moduleDependencyContext", "cx/cpp2GeneratedLocations"})}}}}}};
    auto& cx=result["experimental"]["cx"];
    cx["readOnlySnapshot"]=session.read_only_tsp;
    if(session.read_only_tsp) {
        result["textDocumentSync"]={{"openClose",false},{"change",0},{"save",false}};
        result["workspace"]["workspaceFolders"]={{"supported",false},{"changeNotifications",false}};
        cx["projectFacts"]["load"]=false;
        cx["projectFacts"]["explicitRefresh"]=false;
        Json methods=Json::array();
        for(const auto& method:cx.at("methods"))
            if(cxtsp_readonly_method(method.get<string>()))methods.push_back(method);
        cx["methods"]=std::move(methods);
    }
    return result;
}
int cxtsp(const Options& options) {
    auto session = cxtsp_session(options);
    return serve_editor_transport(session, options);
}
}
