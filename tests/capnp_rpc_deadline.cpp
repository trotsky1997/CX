// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_deadline.hpp>
#include <cx/model/capnp.hpp>
#include <iostream>

#include <cassert>
#include <chrono>
#include <memory>
#include <stop_token>
#include <utility>
#include <vector>

namespace {
using namespace cx::model::capnp::rpc;

constexpr std::uint64_t test_interface = 0x4358525043444c31ULL;
constexpr std::uint16_t test_method = 1;

class LocalEcho final : public Capability {
public:
    unsigned calls=0;
    std::stop_source* stop_after_call=nullptr;
    std::expected<::cx::Buffer, Error> call(
        std::uint64_t interface_id, std::uint16_t method_id,
        ::cx::Bytes parameters, std::stop_token stop) override {
        if (stop.stop_requested()) {
            return std::unexpected(Error{ErrorCode::cancelled, "Call stopped"});
        }
        if (interface_id != test_interface || method_id != test_method) {
            return std::unexpected(Error{ErrorCode::unsupported_method, "Unknown method"});
        }
        ++calls;
        if(stop_after_call) stop_after_call->request_stop();
        return ::cx::Buffer::copy(parameters);
    }
};

} // namespace

int main() {
    CapabilityTable table(1);
    auto echo=std::make_shared<LocalEcho>();
    auto inserted = table.insert(echo);
    assert(inserted);
    LocalRpcSession session(table);

    std::vector<LocalRpcRequest> requests;
    requests.push_back(LocalRpcRequest{*inserted, test_interface, test_method, ::cx::Buffer{}});
    requests.push_back(LocalRpcRequest{*inserted, test_interface, test_method, ::cx::Buffer{}});

    const auto deadline = std::chrono::steady_clock::time_point::max();
    auto outcomes = collect_local_rpc(session, requests, deadline, {}, 1);
    assert(outcomes.size() == 2);
    assert(outcomes[0].has_value());
    assert(outcomes[1].has_value());
    assert(outcomes[0]->empty());
    assert(outcomes[1]->empty());

    std::stop_source stopped;
    stopped.request_stop();
    std::vector<LocalRpcRequest> stopped_requests;
    stopped_requests.push_back(LocalRpcRequest{*inserted, test_interface, test_method, ::cx::Buffer{}});
    auto stopped_outcomes = collect_local_rpc(session, stopped_requests,
        deadline, stopped.get_token());
    assert(stopped_outcomes.size() == 1);
    assert(!stopped_outcomes[0]);
    assert(stopped_outcomes[0].error().code == ErrorCode::cancelled);

    namespace wire=cx::model::capnp;
    auto request=[&](std::uint64_t value){
        wire::Builder builder;
        auto root=builder.root().init_struct({1,0});assert(root&&root->set_scalar<std::uint64_t>(0,value));
        auto bytes=builder.finish();assert(bytes);
        return LocalRpcRequest{*inserted,test_interface,test_method,std::move(*bytes)};
    };
    auto read=[](const cx::Buffer& bytes){
        auto reader=wire::Reader::parse(bytes);assert(reader);
        auto root=reader->root().as_struct();assert(root);
        return root->scalar<std::uint64_t>(0).value();
    };
    // Collector distinguishes a pending consume from terminal errors.
    auto waiting=request(10);
    auto q=session.submit(waiting.capability,waiting.interface_id,waiting.method_id,std::move(waiting.parameters));
    assert(q);
    auto pending=session.consume(*q);assert(!pending&&pending.error().code==ErrorCode::limit);
    assert(session.pending()==1&&session.cancel(*q)&&session.pending()==0);
    std::vector<LocalRpcRequest> real;
    for(auto value:{11,22,33}) real.push_back(request(value));
    auto replies=collect_local_rpc(session,real,deadline,{},2);
    assert(replies.size()==3&&replies[0]&&replies[1]&&replies[2]);
    assert(read(*replies[0])==11&&read(*replies[1])==22&&read(*replies[2])==33);
    assert(echo->calls==5&&session.pending()==0);
    std::vector<LocalRpcRequest> interrupted;
    for(auto value:{44,55,66}) interrupted.push_back(request(value));
    std::stop_source during;echo->stop_after_call=&during;
    auto partial=collect_local_rpc(session,interrupted,deadline,during.get_token(),2);
    echo->stop_after_call=nullptr;
    // A completed result is consumed before the next collection loop observes
    // stop; both the already queued and the not-yet-submitted work are cancelled.
    assert(partial.size()==3&&partial[0]&&read(*partial[0])==44);
    assert(!partial[1]&&partial[1].error().code==ErrorCode::cancelled);
    assert(!partial[2]&&partial[2].error().code==ErrorCode::cancelled);
    assert(echo->calls==6&&session.pending()==0);
    std::vector<LocalRpcRequest> expired;
    expired.push_back(request(77));
    auto timed=collect_local_rpc(session,expired,std::chrono::steady_clock::time_point::min());
    assert(timed.size()==1&&!timed[0]&&timed[0].error().code==ErrorCode::cancelled);
    std::vector<LocalRpcRequest> zero;
    zero.push_back(request(88));
    auto bounded=collect_local_rpc(session,zero,deadline,{},0);
    assert(bounded.size()==1&&!bounded[0]&&bounded[0].error().code==ErrorCode::limit);
    assert(echo->calls==6&&session.pending()==0);
    std::cout<<"PASS native local batch deadline/stop collection\n"
             <<"Observed dispatched="<<echo->calls<<" ordered_native_replies="<<replies.size()
             <<" partial_success=1 cancelled_queued=1 cancelled_unsubmitted=1 expired=1"
             <<" zero_outstanding_budget=1 pending="<<session.pending()
             <<" preserved_value="<<read(*partial[0])<<"\n";
    return 0;
}
