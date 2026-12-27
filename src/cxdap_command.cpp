// SPDX-License-Identifier: Apache-2.0
#include "cxdap_transport.hpp"
#include <iostream>
#include "logging_config.hpp"
#include "cxdap_ipc.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <sstream>
#include <thread>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#else
#include <cerrno>
#include <cstring>
#include <poll.h>
#include <unistd.h>
#endif

namespace cx::debug {
namespace {
std::string_view trim(std::string_view value) {
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.remove_prefix(1);
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) value.remove_suffix(1);
    return value;
}
bool equal_ascii(std::string_view left, std::string_view right) {
    if (left.size() != right.size()) return false;
    for (std::size_t i = 0; i < left.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(left[i])) != std::tolower(static_cast<unsigned char>(right[i]))) return false;
    return true;
}
class StdioInput final : public DebugInput {
public:
    InputState read(char* buffer, std::size_t capacity, std::size_t& size,
                    std::chrono::milliseconds wait, string& error) override {
        size = 0;
#ifdef _WIN32
        const auto input = GetStdHandle(STD_INPUT_HANDLE);
        if (!input || input == INVALID_HANDLE_VALUE) { error = "standard input is unavailable"; return InputState::failed; }
        const auto type = GetFileType(input);
        if (type == FILE_TYPE_PIPE) {
            DWORD available = 0;
            if (!PeekNamedPipe(input, nullptr, 0, nullptr, &available, nullptr)) {
                if (GetLastError() == ERROR_BROKEN_PIPE) return InputState::closed;
                error = "cannot read debugger protocol input"; return InputState::failed;
            }
            if (!available) { std::this_thread::sleep_for(wait); return InputState::idle; }
            capacity = std::min<std::size_t>(capacity, available);
        } else if (type == FILE_TYPE_CHAR) {
            DWORD mode = 0, count = 0;
            if (!GetConsoleMode(input, &mode) || !GetNumberOfConsoleInputEvents(input, &count)) {
                error = "unsupported debugger input handle"; return InputState::failed;
            }
            std::array<INPUT_RECORD, 256> events{};
            DWORD read = 0;
            if (count && !PeekConsoleInputW(input, events.data(), static_cast<DWORD>(events.size()), &read)) {
                error = "cannot inspect console input"; return InputState::failed;
            }
            bool complete = false;
            for (DWORD i = 0; i < read; ++i)
                if (events[i].EventType == KEY_EVENT && events[i].Event.KeyEvent.bKeyDown &&
                    (events[i].Event.KeyEvent.uChar.UnicodeChar == L'\r' || events[i].Event.KeyEvent.uChar.UnicodeChar == L'\n')) complete = true;
            if (!complete) { std::this_thread::sleep_for(wait); return InputState::idle; }
        } else if (type != FILE_TYPE_DISK) {
            error = "unsupported debugger input type"; return InputState::failed;
        }
        DWORD received = 0;
        if (!ReadFile(input, buffer, static_cast<DWORD>(capacity), &received, nullptr)) {
            if (GetLastError() == ERROR_BROKEN_PIPE || GetLastError() == ERROR_HANDLE_EOF) return InputState::closed;
            error = "cannot read debugger input"; return InputState::failed;
        }
        size = received;
#else
        pollfd descriptor{STDIN_FILENO, POLLIN, 0};
        const auto milliseconds = static_cast<int>(std::clamp<long long>(wait.count(), 0, 100));
        const auto ready = ::poll(&descriptor, 1, milliseconds);
        if (ready < 0) {
            if (errno == EINTR) return InputState::idle;
            error = std::strerror(errno); return InputState::failed;
        }
        if (!ready) return InputState::idle;
        if (descriptor.revents & (POLLERR | POLLNVAL)) { error = "debugger input is unavailable"; return InputState::failed; }
        const auto received = ::read(STDIN_FILENO, buffer, capacity);
        if (received < 0) {
            if (errno == EINTR || errno == EAGAIN) return InputState::idle;
            error = std::strerror(errno); return InputState::failed;
        }
        size = static_cast<std::size_t>(received);
#endif
        return size ? InputState::data : InputState::closed;
    }
};
}

std::vector<Json> DapFrames::feed(std::string_view bytes) {
    const auto buffer_limit = options_.max_message_bytes + options_.max_header_bytes + 8192u;
    if (bytes.size() > buffer_limit || buffered_.size() > buffer_limit - bytes.size())
        throw editor::RpcFault(-32600, "DAP input frame exceeds its byte bound");
    buffered_.append(bytes);
    std::vector<Json> messages;
    for (;;) {
        const auto delimiter = buffered_.find("\r\n\r\n");
        if (delimiter == string::npos) {
            if (buffered_.size() > options_.max_header_bytes) throw editor::RpcFault(-32600, "DAP header exceeds its byte bound");
            break;
        }
        const auto header_size = delimiter + 4;
        if (header_size > options_.max_header_bytes) throw editor::RpcFault(-32600, "DAP header exceeds its byte bound");
        std::optional<std::size_t> length;
        std::size_t start = 0;
        while (start < delimiter) {
            const auto end = buffered_.find("\r\n", start);
            const std::string_view line(buffered_.data() + start, end - start);
            const auto colon = line.find(':');
            if (colon == std::string_view::npos) throw editor::RpcFault(-32600, "Malformed DAP header");
            if (equal_ascii(line.substr(0, colon), "content-length")) {
                if (length) throw editor::RpcFault(-32600, "Duplicate DAP Content-Length");
                const auto value = trim(line.substr(colon + 1));
                if (value.empty()) throw editor::RpcFault(-32600, "Missing DAP message length");
                std::size_t parsed = 0;
                for (const auto c : value) {
                    if (c < '0' || c > '9' || parsed > options_.max_message_bytes / 10 ||
                        parsed * 10 + static_cast<unsigned>(c - '0') > options_.max_message_bytes)
                        throw editor::RpcFault(-32600, "Invalid or excessive DAP message length");
                    parsed = parsed * 10 + static_cast<unsigned>(c - '0');
                }
                length = parsed;
            }
            start = end + 2;
        }
        if (!length) throw editor::RpcFault(-32600, "DAP Content-Length is required");
        const auto frame_size = header_size + *length;
        if (buffered_.size() < frame_size) break;
        // The incremental detector never authorizes a frame. The existing
        // strict bounded wire parser still consumes its complete header/body.
        std::istringstream frame(buffered_.substr(0, frame_size));
        auto message = editor::read_message(frame, options_);
        if (!message) throw editor::RpcFault(-32600, "Missing DAP payload");
        messages.push_back(std::move(*message));
        buffered_.erase(0, frame_size);
        if (messages.size() >= 256) throw editor::RpcFault(-32600, "Too many DAP messages in one input chunk");
    }
    return messages;
}
void DapFrames::finish() const {
    if (!buffered_.empty()) throw editor::RpcFault(-32600, "Incomplete DAP frame at end of input");
}
std::unique_ptr<DebugInput> stdio_debug_input() { return std::make_unique<StdioInput>(); }
int serve_dap(DapSession& session, DebugInput& input, std::ostream& output) {
    DapFrames frames;
    std::array<char, 8192> chunk;
    auto publish = [&](const std::vector<Json>& messages) {
        for (const auto& message : messages) editor::write_message(output, message);
    };
    try {
        while (!session.finished()) {
            publish(session.poll(std::chrono::milliseconds(0)));
            if (session.finished()) break;
            std::size_t count = 0; string error;
            const auto state = input.read(chunk.data(), chunk.size(), count, std::chrono::milliseconds(20), error);
            if (state == InputState::failed) { std::cerr << "cxdap: " << error << '\n'; return 2; }
            if (state == InputState::closed) { frames.finish(); return session.finished() ? 0 : 1; }
            if (state != InputState::data) continue;
            if (count > chunk.size()) throw editor::RpcFault(-32603, "Debugger input exceeded its buffer");
            for (const auto& request : frames.feed(std::string_view(chunk.data(), count))) {
                const auto command=request.is_object()&&request.contains("command")&&request["command"].is_string()
                    ? request["command"].get<string>() : string("invalid");
                const std::array fields{logging::Field{"command",command}};
                logging_config::tool_event(logging::Level::debug,"cxdap.protocol","request received",fields);
                auto responses=session.handle(request);
                for(const auto& response:responses)
                    if(response.is_object()&&response.value("type",string{})=="response"&&!response.value("success",false))
                        logging_config::tool_event(logging::Level::warn,"cxdap.protocol","request returned an error",fields);
                publish(responses);
                publish(session.poll(std::chrono::milliseconds(0)));
                if (session.finished()) break;
            }
        }
    } catch (const std::exception& error) { std::cerr << "cxdap transport: " << error.what() << '\n'; return 2; }
    return 0;
}

int cxdap(const Options& options) {
    const auto transport = options.protocol_transport.empty() ? string("stdio") : options.protocol_transport;
    if (transport != "stdio" && transport != "ipc") throw std::runtime_error("CXDAP transport must be stdio or ipc");
    if (transport == "stdio" && !options.protocol_endpoint.empty()) throw std::runtime_error("--endpoint requires --transport ipc");
    if (transport == "ipc" && options.protocol_endpoint.empty()) throw std::runtime_error("CXDAP requires an explicit local IPC endpoint");
    const auto root = options.protocol_directory.empty() ? fs::current_path() : fs::absolute(path(options.protocol_directory));
    const auto root_text = u8(root);
    if (root_text.starts_with("//") || root_text.starts_with("\\\\"))
        throw std::runtime_error("CXDAP serves a local workspace only");
    DapSession session(make_local_engine(), root);
    if (transport == "ipc") return serve_dap_ipc(session, options);
#ifdef _WIN32
    if (_setmode(_fileno(stdin), _O_BINARY) == -1 || _setmode(_fileno(stdout), _O_BINARY) == -1)
        throw std::runtime_error("cannot select binary DAP stdio");
#endif
    auto input = stdio_debug_input();
    return serve_dap(session, *input, std::cout);
}
} // namespace cx::debug
