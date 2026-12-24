// SPDX-License-Identifier: Apache-2.0
#include "editor_ipc.hpp"
#include "editor_cxtsp_readonly.hpp"
#include <iostream>
#include <ios>
#include <utility>
#include <future>

namespace cx::editor {
#if CX_HAS_IPC
namespace {
string ipc_error(const ipc::Error& error) {
    return error.operation + ": " + error.message +
        (error.native_code ? " (native " + std::to_string(error.native_code) + ")" : "");
}
}

IpcStreams::IpcStreams(ipc::Connection connection)
    : connection_(std::move(connection)), input_buffer_(connection_, error_),
      output_buffer_(connection_, error_), input_(&input_buffer_), output_(&output_buffer_) {}
IpcStreams::~IpcStreams() { close(); }
void IpcStreams::close() noexcept { connection_.close(); }

IpcStreams::InputBuffer::int_type IpcStreams::InputBuffer::underflow() {
    if (gptr() && gptr() < egptr()) return traits_type::to_int_type(*gptr());
    if (error_) throw std::ios_base::failure(ipc_error(*error_));
    auto count = connection_.read_some(::cx::MutableBytes(
        reinterpret_cast<std::byte*>(bytes_.data()), bytes_.size()));
    if (!count) {
        error_ = count.error();
        throw std::ios_base::failure(ipc_error(*error_));
    }
    if (*count > bytes_.size()) {
        error_ = ipc::Error{ipc::ErrorCode::system, "read", "Connection returned an excessive byte count"};
        throw std::ios_base::failure(ipc_error(*error_));
    }
    if (!*count) return traits_type::eof();
    setg(bytes_.data(), bytes_.data(), bytes_.data() + *count);
    return traits_type::to_int_type(*gptr());
}
std::streamsize IpcStreams::OutputBuffer::xsputn(const char* data, std::streamsize count) {
    if (count <= 0 || error_) return 0;
    std::size_t sent = 0;
    const auto total = static_cast<std::size_t>(count);
    while (sent < total) {
        auto written = connection_.write_some(::cx::Bytes(
            reinterpret_cast<const std::byte*>(data + sent), total - sent));
        if (!written) { error_ = written.error(); break; }
        if (!*written || *written > total - sent) {
            error_ = ipc::Error{ipc::ErrorCode::closed, "write", "Connection did not accept the remaining bytes"};
            break;
        }
        sent += *written;
    }
    return static_cast<std::streamsize>(sent);
}
IpcStreams::OutputBuffer::int_type IpcStreams::OutputBuffer::overflow(int_type value) {
    if (traits_type::eq_int_type(value, traits_type::eof())) return traits_type::not_eof(value);
    const auto byte = traits_type::to_char_type(value);
    return xsputn(&byte, 1) == 1 ? value : traits_type::eof();
}
int IpcStreams::OutputBuffer::sync() { return error_ ? -1 : 0; }

ipc::Result<ipc::Endpoint> local_protocol_endpoint(std::string_view name) {
#if defined(_WIN32)
    return ipc::Endpoint::named_pipe(name);
#elif defined(__linux__)
    return ipc::Endpoint::unix_socket(name);
#else
    return std::unexpected(ipc::Error{ipc::ErrorCode::unsupported, "endpoint",
        "Editor IPC currently requires Windows named pipes or Linux Unix sockets"});
#endif
}
int serve_ipc_session(Session& session, const ipc::Endpoint& endpoint) {
    ipc::ListenOptions options;
    options.same_user = true;
    options.backlog = 1;
    auto bound = ipc::Listener::listen(endpoint, options);
    if (!bound) throw RpcFault(-32603, "Cannot listen on local protocol endpoint: " + ipc_error(bound.error()));
    auto listener = std::move(*bound);
    auto accepted = listener.accept();
    if (!accepted) throw RpcFault(-32603, "Cannot accept local protocol connection: " + ipc_error(accepted.error()));
    IpcStreams streams(std::move(*accepted));
    // Keep the listener owner alive for the one accepted session. Its destructor
    // removes only the endpoint resources it created, on normal or error exit.
    const auto status = serve_session(session, streams.input(), streams.output());
    if (streams.error()) {
        std::cerr << "protocol IPC: " << ipc_error(*streams.error()) << '\n';
        return 2;
    }
    return status;
}
int serve_ipc_readonly_sessions(const Session& publication, const ipc::Endpoint& endpoint,
                                std::size_t connections) {
    if (!connections || connections>64) throw RpcFault(-32602,"Read-only connection count must be 1 through 64");
    ipc::ListenOptions options;
    options.same_user=true;
    options.backlog=connections;
    auto bound=ipc::Listener::listen(endpoint,options);
    if(!bound)throw RpcFault(-32603,"Cannot listen on CXTSP snapshot endpoint: "+ipc_error(bound.error()));
    auto listener=std::move(*bound);
    return serve_ipc_readonly_sessions(publication,listener,connections);
}
int serve_ipc_readonly_sessions(const Session& publication, ipc::Listener& listener,std::size_t connections) {
    if (!connections || connections>64) throw RpcFault(-32602,"Read-only connection count must be 1 through 64");
    CxtspReadonlyFactory factory(publication);
    std::vector<std::future<int>> readers;
    readers.reserve(connections);
    for(std::size_t i=0;i<connections;++i) {
        auto accepted=listener.accept();
        if(!accepted)throw RpcFault(-32603,"Cannot accept CXTSP snapshot connection: "+ipc_error(accepted.error()));
        readers.push_back(std::async(std::launch::async,[factory,connection=std::move(*accepted)]() mutable {
            auto session=factory.connect();
            IpcStreams streams(std::move(connection));
            const auto status=serve_session(session,streams.input(),streams.output());
            if(streams.error())return 2;
            return status;
        }));
    }
    int result=0;
    for(auto& reader:readers) {
        const auto status=reader.get();
        if(status>result)result=status;
    }
    return result;
}
#endif

int serve_editor_transport(Session& session, const Options& options) {
    const auto transport = options.protocol_transport.empty() ? string("stdio") : options.protocol_transport;
    if (transport == "stdio") {
        if (options.protocol_read_only_connections) throw RpcFault(-32602,"Read-only CXTSP connections require IPC transport");
        if (!options.protocol_endpoint.empty()) throw RpcFault(-32602, "--endpoint requires --transport ipc");
        return serve_session(session, std::cin, std::cout);
    }
    if (transport != "ipc") throw RpcFault(-32602, "Protocol transport must be stdio or ipc");
    if (options.protocol_endpoint.empty()) throw RpcFault(-32602, "IPC protocol service requires an explicit --endpoint");
    if (options.protocol_kind != "lsp" && options.protocol_kind != "tsp")
        throw RpcFault(-32602, "IPC currently serves CXLSP/TSP; debugger adapters use stdio");
    const auto root = u8(session.root);
    if (root.starts_with("//") || root.starts_with("\\\\"))
        throw RpcFault(-32602, "IPC protocol service requires a local workspace root");
#if CX_HAS_IPC
    auto endpoint = local_protocol_endpoint(options.protocol_endpoint);
    if (!endpoint) throw RpcFault(-32602, "Invalid local protocol endpoint: " + ipc_error(endpoint.error()));
    if(options.protocol_read_only_connections) {
        if(!session.native_tsp || options.protocol_kind!="tsp" || session.provider_facts.empty())
            throw RpcFault(-32602,"Read-only CXTSP connections require an explicit native facts publication");
        return serve_ipc_readonly_sessions(session,*endpoint,options.protocol_read_only_connections);
    }
    return serve_ipc_session(session, *endpoint);
#else
    throw RpcFault(-32603, "This CX build does not include the local IPC component");
#endif
}
} // namespace cx::editor
