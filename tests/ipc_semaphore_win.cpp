// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/semaphore.hpp>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdlib>
#include <stop_token>
#include <string>

namespace {
using namespace cx::ipc;
using namespace std::chrono_literals;

void check(bool condition) { if (!condition) std::abort(); }

template<class T>
void check_error(const Result<T>& result, ErrorCode code) {
    check(!result && result.error().code == code);
}

void acquired(NamedSemaphore& semaphore) {
    auto result = semaphore.wait_for(0ms);
    check(result && *result);
}

void empty(NamedSemaphore& semaphore) {
    auto result = semaphore.wait_for(0ms);
    check(result && !*result);
}
} // namespace

int main() {
    using namespace cx::ipc;
    using namespace std::chrono_literals;
    const std::string name = "test." + std::to_string(GetCurrentProcessId()) + "." +
                             std::to_string(GetTickCount64());
    check_error(NamedSemaphore::create("bad\\name", 0, 1), ErrorCode::invalid_endpoint);
    check_error(NamedSemaphore::create(name, 0, 0), ErrorCode::limit);
    check_error(NamedSemaphore::create(name, 2, 1), ErrorCode::limit);
    check_error(NamedSemaphore::open(name, 0), ErrorCode::limit);
    check_error(NamedSemaphore::open(name, 2), ErrorCode::not_found);

    auto created = NamedSemaphore::create(name, 1, 2);
    check(created.has_value());
    auto& owner = *created;
    check(owner.valid());
    check_error(NamedSemaphore::create(name, 0, 2), ErrorCode::already_exists);
    auto opened = NamedSemaphore::open(name, 2);
    check(opened.has_value());
    auto& peer = *opened;

    acquired(peer);
    empty(owner);
    auto timed = peer.wait_for(10ms);
    check(timed && !*timed);
    check(owner.post(2).has_value());
    check_error(peer.post(), ErrorCode::limit);
    check_error(peer.post(0), ErrorCode::limit);
    check_error(peer.post(3), ErrorCode::limit);
    acquired(owner);
    // A failed multi-permit release must leave the original count intact.
    check_error(peer.post(2), ErrorCode::limit);
    acquired(peer);
    empty(owner);

    std::stop_source stop;
    stop.request_stop();
    check(owner.post().has_value());
    check_error(peer.wait_for(1s, stop.get_token()), ErrorCode::interrupted);
    acquired(owner);
    empty(peer);
    check_error(owner.wait_for(-1ms), ErrorCode::limit);

    owner.close();
    check(!owner.valid());
    check_error(owner.post(), ErrorCode::closed);
    check_error(owner.wait_for(0ms), ErrorCode::closed);
    // The Windows object remains named while the opened handle exists.
    check_error(NamedSemaphore::create(name, 0, 2), ErrorCode::already_exists);
    check(peer.post().has_value());
    acquired(peer);
    peer.close();
    check_error(NamedSemaphore::open(name, 2), ErrorCode::not_found);
    auto recreated = NamedSemaphore::create(name, 0, 2);
    check(recreated.has_value());
}
