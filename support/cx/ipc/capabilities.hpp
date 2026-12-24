// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string_view>

namespace cx::ipc {
struct Capabilities {
    std::string_view platform;
    bool unix_socket, named_pipe, timed_io, shared_memory, named_semaphore, named_event, named_mutex;
    bool advisory_file_lock, user_restricted_peer, peer_pid, peer_uid;
    bool frame_messages, json_model, capnp_model, executor_exchange;
};
constexpr Capabilities capabilities() noexcept {
#if defined(_WIN32)
    return {"windows",false,true,true,true,true,true,true,true,true,true,false,true,true,true,true};
#elif defined(__linux__)
    return {"linux",true,false,true,true,true,true,true,true,true,true,true,true,true,true,true};
#else
    return {"unsupported",false,false,false,false,false,false,false,false,false,false,false,false,false,false,false};
#endif
}
} // namespace cx::ipc
