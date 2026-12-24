// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_local_cancel.hpp>

#include <cassert>
#include <chrono>
#include <stop_token>
#include <type_traits>

using namespace cx::model::capnp::rpc;

static_assert(!std::is_copy_constructible_v<LocalCancelSession>);
static_assert(!std::is_copy_assignable_v<LocalCancelSession>);

int main() {
    CapabilityTable table;
    LocalRpcSession::Limits limits;
    limits.max_pending = 2;
    LocalCancelSession session(table, limits);
    const auto future = LocalCancelSession::Clock::time_point::max();

    auto first = session.submit(LocalRpcRequest{}, future);
    auto second = session.submit(LocalRpcRequest{}, future);
    assert(first && second && *first != *second);
    assert(!session.submit(LocalRpcRequest{}, future));
    assert(session.pending() == 2);
    assert(!session.take(*first));
    assert(session.cancel(*first));
    assert(!session.cancel(*first));
    assert(session.pending() == 1);
    assert(session.release(*first));
    assert(!session.release(*first));
    assert(session.release(*second));
    assert(session.pump() == 0);

    std::stop_source stop;
    auto stopped = session.submit(LocalRpcRequest{}, future, stop.get_token());
    auto expired = session.submit(LocalRpcRequest{}, LocalCancelSession::Clock::time_point::min());
    assert(stopped && expired);
    stop.request_stop();
    assert(session.pump(0) == 0);
    assert(session.pump(1) == 1);
    assert(!session.take(*stopped));
    assert(!session.release(*stopped));
    assert(session.pump() == 1);
    assert(session.release(*expired));
    assert(session.pending() == 0);

    auto queued = session.submit(LocalRpcRequest{}, future);
    assert(queued);
    session.close();
    session.close();
    assert(session.closed());
    assert(session.pending() == 0);
    assert(!session.release(*queued));
    assert(!session.submit(LocalRpcRequest{}, future));
    assert(session.pump() == 0);
}
