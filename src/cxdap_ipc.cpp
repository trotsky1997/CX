// SPDX-License-Identifier: Apache-2.0
#include "cxdap_ipc.hpp"
#include <iostream>

#if CX_HAS_IPC
#include "editor_ipc.hpp"
#include <algorithm>
#include <array>
#include <ios>
#include <streambuf>
#include <utility>
#endif

namespace cx::debug {
#if CX_HAS_IPC
namespace {
string describe_error(const ipc::Error& error) {
    return error.operation + ": " + error.message +
        (error.native_code ? " (native " + std::to_string(error.native_code) + ")" : "");
}

class ConnectionInput final : public DebugInput {
    ipc::Connection& connection_;
public:
    explicit ConnectionInput(ipc::Connection& connection) : connection_(connection) {}
    InputState read(char* data, std::size_t capacity, std::size_t& size,
                    std::chrono::milliseconds wait, string& error) override {
        size = 0;
        error.clear();
        if (!capacity) { error = "Empty debugger input buffer"; return InputState::failed; }
        auto result = connection_.read_some_for(
            ::cx::MutableBytes(reinterpret_cast<std::byte*>(data), capacity), wait);
        if (!result) {
            if (result.error().code == ipc::ErrorCode::timeout ||
                result.error().code == ipc::ErrorCode::would_block) return InputState::idle;
            error = describe_error(result.error());
            return InputState::failed;
        }
        if (*result > capacity) { error = "Excessive debugger input count"; return InputState::failed; }
        size = *result;
        return size ? InputState::data : InputState::closed;
    }
};

class ConnectionOutput final : public std::streambuf {
    ipc::Connection& connection_;
    string error_;
    static constexpr auto write_limit = std::chrono::seconds(30);
protected:
    std::streamsize xsputn(const char* data, std::streamsize count) override {
        if (count <= 0 || !error_.empty()) return 0;
        const auto deadline = std::chrono::steady_clock::now() + write_limit;
        const auto total = static_cast<std::size_t>(count);
        std::size_t sent = 0;
        while (sent < total) {
            const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(
                deadline - std::chrono::steady_clock::now());
            if (remaining.count() <= 0) { error_ = "Debugger output timed out"; break; }
            auto result = connection_.write_some_for(::cx::Bytes(
                reinterpret_cast<const std::byte*>(data + sent), total - sent), remaining);
            if (!result) { error_ = describe_error(result.error()); break; }
            if (!*result || *result > total - sent) {
                error_ = "Invalid debugger output count";
                break;
            }
            sent += *result;
        }
        return static_cast<std::streamsize>(sent);
    }
    int_type overflow(int_type value) override {
        if (traits_type::eq_int_type(value, traits_type::eof()))
            return error_.empty() ? traits_type::not_eof(value) : traits_type::eof();
        const char byte = traits_type::to_char_type(value);
        return xsputn(&byte, 1) == 1 ? value : traits_type::eof();
    }
    int sync() override { return error_.empty() ? 0 : -1; }
public:
    explicit ConnectionOutput(ipc::Connection& connection) : connection_(connection) {}
    const string& error() const noexcept { return error_; }
};
}

int serve_dap_connection(DapSession& session, ipc::Connection connection) {
    ConnectionInput input(connection);
    ConnectionOutput buffer(connection);
    std::ostream output(&buffer);
    const int status = serve_dap(session, input, output);
    if (!output || !buffer.error().empty()) {
        std::cerr << "cxdap IPC: " << (buffer.error().empty() ? "Output failed" : buffer.error()) << '\n';
        return 2;
    }
    return status;
}
#endif

int serve_dap_ipc(DapSession& session, const Options& options) {
#if CX_HAS_IPC
    if (options.protocol_endpoint.empty()) {
        std::cerr << "cxdap IPC: An explicit local endpoint is required\n";
        return 2;
    }
    auto endpoint = editor::local_protocol_endpoint(options.protocol_endpoint);
    if (!endpoint) {
        std::cerr << "cxdap IPC: " << describe_error(endpoint.error()) << '\n';
        return 2;
    }
    ipc::ListenOptions listen_options;
    listen_options.same_user = true;
    listen_options.backlog = 1;
    auto bound = ipc::Listener::listen(*endpoint, listen_options);
    if (!bound) {
        std::cerr << "cxdap IPC: " << describe_error(bound.error()) << '\n';
        return 2;
    }
    auto listener = std::move(*bound);
    auto accepted = listener.accept();
    if (!accepted) {
        std::cerr << "cxdap IPC: " << describe_error(accepted.error()) << '\n';
        return 2;
    }
    return serve_dap_connection(session, std::move(*accepted));
#else
    (void)session;
    (void)options;
    std::cerr << "cxdap IPC: This build does not include local IPC\n";
    return 2;
#endif
}
} // namespace cx::debug
