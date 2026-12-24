// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cxdap.hpp"
#include "editor_protocol.hpp"
#include <string_view>

namespace cx::debug {
enum class InputState { data, idle, closed, failed };
class DebugInput {
public:
    virtual ~DebugInput() = default;
    virtual InputState read(char*, std::size_t capacity, std::size_t& size,
                            std::chrono::milliseconds wait, string& error) = 0;
};
class DapFrames {
    string buffered_;
    editor::WireOptions options_;
public:
    explicit DapFrames(editor::WireOptions options = {}) : options_(options) {}
    std::vector<Json> feed(std::string_view);
    void finish() const;
};
std::unique_ptr<DebugInput> stdio_debug_input();
int serve_dap(DapSession&, DebugInput&, std::ostream&);
}
