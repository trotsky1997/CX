// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include "editor_protocol.hpp"

#ifndef CX_HAS_IPC
#define CX_HAS_IPC 0
#endif

#if CX_HAS_IPC
#include <cx/ipc/endpoint.hpp>
#include <array>
#include <istream>
#include <ostream>
#include <streambuf>

namespace cx::editor {

// One owner for both directions of one local connection. Its streams are used
// sequentially on the owning session thread; they retain the original LSP/TSP
// Content-Length byte framing and do not add an IPC frame around it.
class IpcStreams {
    ipc::Connection connection_;
    std::optional<ipc::Error> error_;
    class InputBuffer final : public std::streambuf {
        ipc::Connection& connection_;
        std::optional<ipc::Error>& error_;
        std::array<char, 8192> bytes_{};
    protected:
        int_type underflow() override;
    public:
        InputBuffer(ipc::Connection& connection, std::optional<ipc::Error>& error)
            : connection_(connection), error_(error) {}
    } input_buffer_;
    class OutputBuffer final : public std::streambuf {
        ipc::Connection& connection_;
        std::optional<ipc::Error>& error_;
    protected:
        std::streamsize xsputn(const char*, std::streamsize) override;
        int_type overflow(int_type) override;
        int sync() override;
    public:
        OutputBuffer(ipc::Connection& connection, std::optional<ipc::Error>& error)
            : connection_(connection), error_(error) {}
    } output_buffer_;
    std::istream input_;
    std::ostream output_;
public:
    explicit IpcStreams(ipc::Connection connection);
    ~IpcStreams();
    IpcStreams(const IpcStreams&) = delete;
    IpcStreams& operator=(const IpcStreams&) = delete;
    IpcStreams(IpcStreams&&) = delete;
    IpcStreams& operator=(IpcStreams&&) = delete;
    std::istream& input() noexcept { return input_; }
    std::ostream& output() noexcept { return output_; }
    const std::optional<ipc::Error>& error() const noexcept { return error_; }
    bool open() const noexcept { return connection_.open(); }
    void close() noexcept;
};

// Windows accepts a logical pipe name; Linux accepts an absolute socket path.
// No endpoint is inferred from the project name or user directory.
ipc::Result<ipc::Endpoint> local_protocol_endpoint(std::string_view name);
int serve_ipc_session(Session&, const ipc::Endpoint&);
int serve_ipc_readonly_sessions(const Session&, const ipc::Endpoint&, std::size_t);
int serve_ipc_readonly_sessions(const Session&, ipc::Listener&, std::size_t);
} // namespace cx::editor
#endif

namespace cx::editor {
// Available in stdio-only builds too, with an explicit error for unavailable IPC.
int serve_editor_transport(Session&, const Options&);
} // namespace cx::editor
