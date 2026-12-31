// SPDX-License-Identifier: Apache-2.0
#include "editor_protocol.hpp"
#include <iostream>
#include "editor_ipc.hpp"
#include "editor_cxtsp.hpp"
#include "service.hpp"
#include "backend_extensions.hpp"
#include "pattern_consumers.hpp"
#include <array>
#include <fstream>
#include <string_view>
#ifdef _WIN32
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#endif

namespace cx::editor {
namespace {
Json input_file(const Path& file) {
    std::ifstream input(file,std::ios::binary);
    if (!input) fail("protocol_input","cannot open the declared protocol input");
    string data; std::array<char,8192> chunk{};
    while (input) {
        input.read(chunk.data(),static_cast<std::streamsize>(chunk.size()));
        const auto size=static_cast<std::size_t>(input.gcount());
        if (size>16u*1024u*1024u-data.size()) fail("protocol_input","protocol input exceeds 16 MiB");
        data.append(chunk.data(),size);
    }
    if (!input.eof()) fail("protocol_input","cannot finish reading the protocol input");
    try { return Json::parse(data); }
    catch(const Json::exception&) { fail("protocol_input","declared protocol input is not valid JSON"); }
}
Path declared_path(const Path& root,const string& value) {
    auto result=path(value);
    return (result.is_absolute() ? result : root/result).lexically_normal();
}
Json project_settings(const Session& session) {
    Json request=Json::object();
    if (session.configuration.is_object()) {
        if (session.configuration.contains("project")) request["project"]=session.configuration["project"];
        if (session.configuration.contains("settings")) request["settings"]=session.configuration["settings"];
        if (session.configuration.contains("configuration")) request["configuration"]=session.configuration["configuration"];
    }
    return project_configuration(session.root,request);
}
Json facts_for_operation(const Session& session,const Json& observations) {
    if (observations.is_object() && observations.value("format", string{}) == "cx-python-type-records/1") return normalize_facts(observations);
    return cxc_editor_facts(observations);
}
Json negotiated_result(const Session& session,Json result) {
    if (!result.is_object()) return result;
    result["capabilities"]=negotiated_capabilities(session);
    return result;
}
} // namespace
int command(const Options& options) {
    const auto transport = options.protocol_transport.empty() ? string("stdio") : options.protocol_transport;
    if (transport != "stdio" && transport != "ipc") fail("protocol_transport", "use stdio or ipc");
    if (options.protocol_operation != "serve" && (transport != "stdio" || !options.protocol_endpoint.empty()))
        fail("protocol_transport", "--transport and --endpoint select a serve connection");
    if (transport == "stdio" && !options.protocol_endpoint.empty())
        fail("protocol_transport", "--endpoint requires --transport ipc");
    if (transport == "ipc" && options.protocol_kind != "lsp" && options.protocol_kind != "tsp" && options.protocol_kind != "dap")
        fail("protocol_transport", "use lsp, tsp or dap for local IPC");
    if (options.protocol_operation == "serve" && options.protocol_kind == "lsp")
        return cxlsp(options);
    if (options.protocol_operation == "serve" && options.protocol_kind == "tsp" && options.tsp_provider == "cxtsp")
        return cxtsp(options);
    if (options.protocol_operation == "capabilities" && options.protocol_kind == "tsp" && options.tsp_provider == "cxtsp") {
        auto native = cxtsp_session(options); std::cout << cxtsp_capabilities(native).dump(2) << '\n'; return 0;
    }
    if (options.protocol_kind == "tsp" && options.tsp_provider != "cxtsp" && options.tsp_provider != "python-facts")
        fail("protocol_provider", "use cxtsp or explicit python-facts compatibility");
    Session session;
    session.root=options.protocol_directory.empty() ? fs::current_path() : fs::absolute(path(options.protocol_directory));
    if (!options.protocol_facts.empty()) {
        session.facts=normalize_facts(input_file(declared_path(session.root,options.protocol_facts)));
        session.snapshot=session.facts.value("snapshot", std::uint64_t{0});
    }
    const auto operation=options.protocol_operation;
    if (operation=="facts") {
        if (options.protocol_input.empty()) fail("protocol_input","facts needs --from");
        std::cout << facts_for_operation(session,input_file(declared_path(session.root,options.protocol_input))).dump(2) << '\n';
        return 0;
    }
    if (operation=="project-config") {
        Json request=options.protocol_input.empty() ? Json::object() : input_file(declared_path(session.root,options.protocol_input));
        if (!request.is_object()) fail("protocol_input","project-config input must be a JSON object");
        std::cout << project_configuration(session.root,request).dump(2) << '\n';
        return 0;
    }
    if (operation=="capabilities") {
        std::cout << agent_request(session,"cx/capabilities",Json::object()).dump(2) << '\n'; return 0;
    }
    if (operation=="debug-config") {
        if (options.protocol_input.empty()) fail("protocol_input","debug-config needs --from");
        auto request = input_file(declared_path(session.root,options.protocol_input));
        if (request.is_object() && !request.contains("backend") && !options.protocol_backend.empty() && options.protocol_backend != "cxdap")
            request["backend"] = options.protocol_backend;
        std::cout << debug_configuration(session,request).dump(2) << '\n';
        return 0;
    }
    if (operation=="query") {
        Json params=options.protocol_input.empty() ? Json::object() : input_file(declared_path(session.root,options.protocol_input));
        const auto& method=options.protocol_method;
        Json result=method.starts_with("typeServer/") ? tsp_request(session,method,params)
            : method.starts_with("cx/") ? agent_request(session,method,params)
            : lsp_features(session,method,params);
        std::cout << Json{{"format","cx-editor-query/1"},{"method",method},{"snapshot",session.snapshot},{"result",result}}.dump(2) << '\n';
        return 0;
    }
    if (operation!="serve") fail("protocol_operation","unknown protocol operation");
    if (options.protocol_kind=="dap") {
        Options adapter=options; adapter.command="dap";
        return project_service(adapter);
    }
    if (options.protocol_kind!="lsp" && options.protocol_kind!="tsp")
        fail("protocol_kind","use lsp, tsp or dap");
    return serve_editor_transport(session, options);
}
} // namespace cx::editor
