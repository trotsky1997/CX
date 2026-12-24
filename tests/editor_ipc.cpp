// SPDX-License-Identifier: Apache-2.0
// Unit/integration source for the actual owning IPC streams and editor session.
// This file has not been executed as part of the implementation work.
#include "../src/editor_ipc.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <future>
#include <iostream>
#include <sstream>
#include <stdexcept>

using namespace cx;
using namespace cx::editor;

#if CX_HAS_IPC
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
ipc::Endpoint endpoint() {
    static std::atomic<unsigned> sequence{0};
    const auto name = "editor-unit-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
        "-" + std::to_string(++sequence);
#ifdef _WIN32
    auto selected = local_protocol_endpoint(name);
#else
    auto selected = local_protocol_endpoint(u8(fs::temp_directory_path() / (name + ".sock")));
#endif
    require(selected.has_value(), "explicit local endpoint could not be created");
    return *selected;
}
ipc::Listener listen(const ipc::Endpoint& selected) {
    auto bound = ipc::Listener::listen(selected, {.backlog = 1, .same_user = true});
    require(bound.has_value(), "explicit local endpoint could not listen");
    return std::move(*bound);
}
IpcStreams connect(const ipc::Endpoint& selected) {
    auto connection = ipc::Connection::connect(selected, {std::chrono::seconds(3), true});
    require(connection.has_value(), "same-user local connection could not open");
    // The returned prvalue constructs the stream owner directly; IpcStreams is
    // deliberately not movable because its streambufs refer to its connection.
    return IpcStreams(std::move(*connection));
}
void fragments(std::ostream& output, const Json& message) {
    std::ostringstream frame;
    write_message(frame, message);
    const auto bytes = frame.str();
    for (std::size_t offset = 0; offset < bytes.size();) {
        const auto count = std::min<std::size_t>(1 + offset % 7, bytes.size() - offset);
        output.write(bytes.data() + offset, static_cast<std::streamsize>(count));
        output.flush();
        require(output.good(), "fragmented IPC byte write failed");
        offset += count;
    }
}
Json response(IpcStreams& stream, int id) {
    for (;;) {
        const auto message = read_message(stream.input());
        require(message.has_value(), "connection ended before its JSON-RPC response");
        if (!message->contains("id") || (*message)["id"] != id) continue;
        require(!message->contains("error"), "JSON-RPC request returned an unexpected error");
        return message->at("result");
    }
}
void actual_editor_session() {
    const auto selected = endpoint();
    auto listener = listen(selected);
    const auto root = fs::current_path();
    auto server = std::async(std::launch::async, [listener = std::move(listener), root]() mutable {
        auto accepted = listener.accept_for(std::chrono::seconds(5));
        require(accepted.has_value(), "single editor session was not accepted");
        IpcStreams stream(std::move(*accepted));
        require(!accepted->open() && stream.open(), "stream owner must take the actual Connection");
        Session session;
        session.root = root;
        session.local_provider = true;
        const auto status = serve_session(session, stream.input(), stream.output());
        require(!stream.error(), "editor transport unexpectedly failed");
        require(session.documents.size() == 1 && session.shutdown && session.exit,
            "IPC must reach the same document and shutdown session state");
        return status;
    });
    auto stream = connect(selected);
    fragments(stream.output(), {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"},
        {"params", {{"rootUri", document_file_uri(root)}}}});
    const auto initialized = response(stream, 1);
    require(initialized["capabilities"]["positionEncoding"] == "utf-16", "IPC initialization must expose the actual CXLSP capabilities");
    const auto uri = document_file_uri(root / "ipc-unsaved.cpp");
    const string text = "// 😀 current unsaved buffer\nint value = 1;\nint use() { return value; }\n";
    fragments(stream.output(), {{"jsonrpc", "2.0"}, {"method", "textDocument/didOpen"},
        {"params", {{"textDocument", {{"uri", uri}, {"languageId", "cpp"}, {"version", 7}, {"text", text}}}}}});
    fragments(stream.output(), {{"jsonrpc", "2.0"}, {"id", 2}, {"method", "textDocument/documentSymbol"},
        {"params", {{"textDocument", {{"uri", uri}}}}}});
    const auto symbols = response(stream, 2);
    bool value_found = false;
    for (const auto& symbol : symbols) if (symbol.value("name", string{}) == "value") value_found = true;
    require(value_found, "unsaved document symbols must be served over the actual IPC connection");
    fragments(stream.output(), {{"jsonrpc", "2.0"}, {"id", 3}, {"method", "typeServer/getSnapshot"}, {"params", Json::object()}});
    require(response(stream, 3).is_number_integer(), "TSP must share the IPC editor session snapshot");
    fragments(stream.output(), {{"jsonrpc", "2.0"}, {"id", 4}, {"method", "shutdown"}, {"params", nullptr}});
    require(response(stream, 4).is_null(), "normal LSP shutdown response must retain its shape");
    fragments(stream.output(), {{"jsonrpc", "2.0"}, {"method", "exit"}});
    require(server.get() == 0, "IPC editor session must honor shutdown followed by exit");
    require(!read_message(stream.input()), "the owned connection must close when the single server session ends");
    stream.close();
#ifndef _WIN32
    require(!fs::exists(path(selected.address)), "listener must clean only its own socket endpoint after the session");
#endif
}
void readonly_snapshot_connections() {
    const auto selected=endpoint();
    auto listener=listen(selected);
    const auto root=fs::current_path();
    const auto uri=document_file_uri(root/"readonly-cpp.cpp");
    Session publication;
    publication.root=root;
    publication.snapshot=27;
    publication.local_provider=true;
    publication.native_tsp=true;
    publication.provider_facts={{"snapshot",27},{"documents",{{uri,{{"version",1},{"sourceText","int x;"},{"language","cpp"},{"types",Json::array()}}}}}};
    publication.facts=publication.provider_facts;
    auto server=std::async(std::launch::async,[listener=std::move(listener),publication=std::move(publication)]() mutable {
        return serve_ipc_readonly_sessions(publication,listener,2);
    });
    auto first=connect(selected);
    auto second=connect(selected);
    for(auto* stream:{&first,&second}) {
        fragments(stream->output(),{{"jsonrpc","2.0"},{"id",1},{"method","initialize"},{"params",{{"rootUri",document_file_uri(root)}}}});
        const auto initialized=response(*stream,1);
        require(initialized["capabilities"]["experimental"]["cx"]["readOnlySnapshot"]==true,"connection must negotiate read-only native snapshot");
        fragments(stream->output(),{{"jsonrpc","2.0"},{"id",2},{"method","typeServer/getSnapshot"},{"params",Json::object()}});
        require(response(*stream,2)==27,"both readers must use the same published snapshot");
    }
    fragments(first.output(),{{"jsonrpc","2.0"},{"id",3},{"method","shutdown"},{"params",nullptr}});
    require(response(first,3).is_null(),"first reader shutdown");
    fragments(first.output(),{{"jsonrpc","2.0"},{"method","exit"}});
    fragments(second.output(),{{"jsonrpc","2.0"},{"id",4},{"method","typeServer/getSnapshot"},{"params",Json::object()}});
    require(response(second,4)==27,"closing one reader must not change another connection");
    fragments(second.output(),{{"jsonrpc","2.0"},{"id",5},{"method","shutdown"},{"params",nullptr}});
    require(response(second,5).is_null(),"second reader shutdown");
    fragments(second.output(),{{"jsonrpc","2.0"},{"method","exit"}});
    require(server.get()==0,"read-only multi-connection transport must finish after both readers");
}
void truncated_input_is_not_clean_eof() {
    const auto selected = endpoint();
    auto listener = listen(selected);
    auto server = std::async(std::launch::async, [listener = std::move(listener)]() mutable {
        auto accepted = listener.accept_for(std::chrono::seconds(5));
        require(accepted.has_value(), "truncated-frame client was not accepted");
        IpcStreams stream(std::move(*accepted));
        try { (void)read_message(stream.input()); }
        catch (const std::exception&) { return true; }
        return false;
    });
    auto stream = connect(selected);
    stream.output() << "Content-Length: 100\r\n\r\n{\"id\":1}";
    stream.output().flush();
    stream.close();
    require(server.get(), "truncated Content-Length payload must use the original framing error path");
}
void explicit_endpoint_and_transport_errors() {
#ifdef _WIN32
    require(!local_protocol_endpoint("\\\\server\\pipe\\remote"), "remote/full pipe paths must not become local logical names");
#else
    require(!local_protocol_endpoint("relative.sock"), "relative Unix socket paths must not be inferred");
#endif
    Session session;
    session.root = fs::current_path();
    Options options;
    options.protocol_transport = "ipc";
    bool missing_endpoint = false;
    try { (void)serve_editor_transport(session, options); }
    catch (const RpcFault& fault) { missing_endpoint = fault.code == -32602; }
    require(missing_endpoint, "IPC requires an explicit endpoint before listening");
    options.protocol_endpoint = "declared";
    options.protocol_kind = "dap";
    bool unsupported_dap = false;
    try { (void)serve_editor_transport(session, options); }
    catch (const RpcFault& fault) { unsupported_dap = fault.code == -32602; }
    require(unsupported_dap, "DAP must not silently become a different IPC protocol");
}
}
#endif

int main() {
#if CX_HAS_IPC
    try {
        explicit_endpoint_and_transport_errors();
        actual_editor_session();
        readonly_snapshot_connections();
        truncated_input_is_not_clean_eof();
        return 0;
    } catch (const std::exception& failure) {
        std::cerr << failure.what() << '\n';
        return 1;
    }
#else
    std::cerr << "editor_ipc unit requires the CX IPC component\n";
    return 77;
#endif
}
