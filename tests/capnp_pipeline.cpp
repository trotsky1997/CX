// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_pipeline.hpp>
#include <cx/model/capnp.hpp>
#include <cassert>
#include <iostream>
#include <memory>
#include <vector>

using namespace cx::model::capnp::rpc;
namespace wire=cx::model::capnp;
class RecordingCapability final : public Capability {
public:
    std::vector<std::uint16_t> methods;
    std::expected<::cx::Buffer, Error> call(std::uint64_t, std::uint16_t method,
        ::cx::Bytes bytes, std::stop_token) override {
        methods.push_back(method);
        return ::cx::Buffer::copy(bytes);
    }
};
static cx::Buffer request(std::uint64_t value) {
    wire::Builder builder;auto object=builder.root().init_struct({1,0});
    assert(object&&object->set_scalar<std::uint64_t>(0,value));
    auto image=builder.finish();assert(image);return std::move(*image);
}
static std::uint64_t value(QuestionResult result) {
    assert(result.state==QuestionState::fulfilled);
    auto image=std::move(result).take_buffer();
    auto reader=wire::Reader::parse(image);assert(reader);
    auto object=reader->root().as_struct();assert(object);
    return object->scalar<std::uint64_t>(0).value();
}
int main() {
    CapabilityTable table(4);
    auto capability=std::make_shared<RecordingCapability>();auto inserted=table.insert(capability);assert(inserted);
    LocalRpcSession session(table);
    LocalCapnpPipeline::Limits limits;limits.max_queued_calls=3;
    LocalCapnpPipeline pipeline(session,table,limits);
    auto promise=pipeline.reserve();assert(promise);
    auto first=pipeline.enqueue(*promise,7,1,request(11));
    auto cancelled=pipeline.enqueue(*promise,7,2,request(22));
    auto last=pipeline.enqueue(*promise,7,3,request(33));
    assert(first&&cancelled&&last);
    auto full=pipeline.enqueue(*promise,7,4,request(44));assert(!full&&full.error().code==ErrorCode::limit);
    auto waiting=pipeline.consume(*first);assert(!waiting&&waiting.error().code==ErrorCode::limit);
    assert(pipeline.cancel(*cancelled));
    auto resolved=pipeline.resolve(*promise,*inserted);assert(resolved&&resolved->size()==2);
    assert(!pipeline.resolve(*promise,*inserted)); // a promise resolves once.
    waiting=pipeline.consume(*first);assert(!waiting&&waiting.error().code==ErrorCode::limit);
    assert(session.pump()==2);
    auto a=pipeline.consume(*first),b=pipeline.consume(*last);
    assert(a&&b&&value(std::move(*a))==11&&value(std::move(*b))==33);
    assert(!pipeline.consume(*first)&&!pipeline.consume(*cancelled));
    auto failed=pipeline.reserve();assert(failed);
    Error cause{ErrorCode::failed,"upstream failed"};assert(pipeline.fail(*failed,cause));
    auto rejected=pipeline.enqueue(*failed,7,4,request(44));assert(!rejected&&rejected.error().message==cause.message);
    // A call submitted after resolution is retrieved by the owning call ID,
    // not by resolving the already-terminal promise a second time.
    auto still_live=pipeline.enqueue(*promise,7,5,request(55));assert(still_live);
    assert(table.release(*inserted));assert(session.pump()==1);
    auto late=pipeline.consume(*still_live);assert(late&&value(std::move(*late))==55);
    assert(!pipeline.consume(*still_live));
    auto discarded=pipeline.enqueue(*promise,7,6,request(66));assert(discarded);
    auto queued=pipeline.enqueue(*promise,7,7,request(77));assert(queued);
    assert(session.pump(1)==1&&session.pending()==1);
    pipeline.close();
    assert(pipeline.closed()&&!session.closed()&&session.pending()==0&&session.pump()==0);
    assert(!table.resolve(*inserted));
    assert((capability->methods==std::vector<std::uint16_t>{1,3,5,6}));
    // If resolving two previously queued calls into a one-pending session
    // fails on the second submission, no partial unowned call may remain.
    auto replacement=table.insert(capability);assert(replacement);
    LocalRpcSession::Limits small;small.max_pending=1;
    LocalRpcSession bounded(table,small);LocalCapnpPipeline rollback(bounded,table);
    auto p=rollback.reserve();assert(p);
    assert(rollback.enqueue(*p,7,8,request(88))&&rollback.enqueue(*p,7,9,request(99)));
    auto failed_resolution=rollback.resolve(*p,*replacement);
    assert(!failed_resolution&&failed_resolution.error().code==ErrorCode::limit);
    assert(bounded.pending()==0&&bounded.pump()==0&&capability->methods.size()==4);
    rollback.close();assert(table.release(*replacement));
    std::cout<<"PASS native local capability promise pipeline lifecycle\n"
             <<"Observed ordered_pre_resolution=2 post_resolution=1 real_dispatch="<<capability->methods.size()
             <<" returned_values=11,33,55 queue_limit=1 queued_cancel=1 failed_promise=1"
             <<" closed_queued=1 closed_fulfilled=1 rollback_children=1 pending="<<bounded.pending()<<"\n";
}
