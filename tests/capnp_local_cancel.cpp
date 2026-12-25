// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_local_cancel.hpp>
#include <cx/model/capnp.hpp>
#include <iostream>

#include <cassert>
#include <chrono>
#include <stop_token>
#include <type_traits>

using namespace cx::model::capnp::rpc;

static_assert(!std::is_copy_constructible_v<LocalCancelSession>);
static_assert(!std::is_copy_assignable_v<LocalCancelSession>);

namespace wire=cx::model::capnp;
struct Echo:Capability {
    unsigned calls=0;
    std::stop_source* stop=nullptr;
    std::expected<cx::Buffer,Error> call(std::uint64_t interface_id,std::uint16_t method,
        cx::Bytes request,std::stop_token) override {
        assert(interface_id==17);
        ++calls;
        if(method==1&&stop) stop->request_stop();
        return cx::Buffer::copy(request);
    }
};
int main() {
    CapabilityTable table(2);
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

    auto echo=std::make_shared<Echo>(); auto capability=table.insert(echo); assert(capability);
    auto request=[&](std::uint16_t method) {
        wire::Builder builder;
        auto root=builder.root().init_struct({1,0});assert(root&&root->set_scalar<std::uint64_t>(0,42));
        auto frame=builder.finish();assert(frame);
        return LocalRpcRequest{*capability,17,method,std::move(*frame)};
    };
    auto completed=session.submit(request(0),future);
    auto discarded=session.submit(request(0),future);
    assert(completed&&discarded&&session.pump(2)==2&&echo->calls==2);
    assert(session.pending()==0&&!session.cancel(*completed));
    auto response=session.take(*completed);assert(response&&response->state==QuestionState::fulfilled);
    auto owned=std::move(*response).take_buffer();
    auto reader=wire::Reader::parse(owned);assert(reader);
    auto value=reader->root().as_struct();assert(value&&value->scalar<std::uint64_t>(0).value()==42);
    assert(!session.take(*completed)&&session.release(*discarded)&&!session.release(*discarded));
    // Stop during an ordinary synchronous capability call wins over the
    // completed response. The callback still executes and returns its value.
    std::stop_source during; echo->stop=&during;
    auto suppressed=session.submit(request(1),future,during.get_token());
    assert(suppressed&&session.pump(1)==1&&echo->calls==3&&during.stop_requested());
    assert(!session.take(*suppressed)&&!session.release(*suppressed));
    std::stop_source before;before.request_stop();
    auto never1=session.submit(request(0),future,before.get_token());
    auto never2=session.submit(request(0),LocalCancelSession::Clock::time_point::min());
    assert(never1&&never2&&session.pump(2)==2&&echo->calls==3);
    assert(!session.take(*never1)&&session.release(*never2));
    assert(session.pending()==0);
    std::cout<<"PASS local cancellation owning actual response workflow\n"
             <<"Observed dispatched="<<echo->calls<<" consumed_responses=1 released_responses=1"
             <<" suppressed_after_dispatch=1 cancelled_before_dispatch=2 response_bytes="<<owned.size()
             <<" response_value="<<value->scalar<std::uint64_t>(0).value()<<" pending="<<session.pending()<<"\n";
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
