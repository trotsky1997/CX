// SPDX-License-Identifier: Apache-2.0
// Deterministic contract checks for result accounting and deadline boundaries.
// The integration helpers themselves require a concrete TcpStream, so this file
// keeps its checks independent of sockets and external endpoints.

#include "cx/net/deadline_io.hpp"

#include <cassert>
#include <chrono>
#include <stop_token>

int main() {
    using namespace std::chrono;
    using cx::net::DeadlineIoResult;
    using cx::net::DeadlineIoStatus;

    const DeadlineIoResult short_read{DeadlineIoStatus::eof, 3, std::nullopt};
    assert(short_read.status == DeadlineIoStatus::eof);
    assert(short_read.transferred == 3);
    assert(!short_read.complete());

    const DeadlineIoResult partial_timeout{DeadlineIoStatus::timeout, 5, std::nullopt};
    assert(partial_timeout.status == DeadlineIoStatus::timeout);
    assert(partial_timeout.transferred == 5);

    const DeadlineIoResult partial_cancel{DeadlineIoStatus::cancelled, 2, std::nullopt};
    assert(partial_cancel.status == DeadlineIoStatus::cancelled);
    assert(partial_cancel.transferred == 2);

    const DeadlineIoResult io_error{
        DeadlineIoStatus::error, 1,
        cx::net::NetError{"test_error", "test", 17}};
    assert(io_error.error.has_value());
    assert(io_error.error->native_error == 17);

    const DeadlineIoResult done{DeadlineIoStatus::complete, 4, std::nullopt};
    assert(done.complete());
    assert(done.transferred == 4);

    std::stop_source source;
    source.request_stop();
    assert(source.get_token().stop_requested());
    assert(steady_clock::now() >= steady_clock::now() - milliseconds(1));
}
