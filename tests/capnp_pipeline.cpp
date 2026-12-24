// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_pipeline.hpp>

#include <cassert>
#include <memory>
#include <vector>

using namespace cx::model::capnp::rpc;

class RecordingCapability final : public Capability {
public:
    std::vector<std::uint16_t> methods;
    std::expected<::cx::Buffer, Error> call(std::uint64_t, std::uint16_t method,
        ::cx::Bytes, std::stop_token) override {
        methods.push_back(method);
        return ::cx::Buffer{};
    }
};

int main() {
    CapabilityTable table(4);
    auto capability = std::make_shared<RecordingCapability>();
    auto inserted = table.insert(capability);
    assert(inserted);
    LocalRpcSession session(table);
    LocalCapnpPipeline pipeline(session, table);

    auto promise = pipeline.reserve();
    assert(promise);
    auto first = pipeline.enqueue(*promise, 7, 1, {});
    auto cancelled = pipeline.enqueue(*promise, 7, 2, {});
    auto last = pipeline.enqueue(*promise, 7, 3, {});
    assert(first && cancelled && last);
    assert(pipeline.cancel(*cancelled));

    auto resolved = pipeline.resolve(*promise, *inserted);
    assert(resolved && resolved->size() == 2);
    assert(session.pump() == 2);
    auto a = session.consume((*resolved)[0]);
    auto b = session.consume((*resolved)[1]);
    assert(a && b);
    assert((capability->methods == std::vector<std::uint16_t>{1, 3}));

    auto failed = pipeline.reserve();
    assert(failed);
    Error cause{ErrorCode::failed, "upstream failed"};
    assert(pipeline.fail(*failed, cause));
    auto rejected = pipeline.enqueue(*failed, 7, 4, {});
    assert(!rejected && rejected.error().message == cause.message);

    auto retained = pipeline.reserve();
    assert(retained);
    assert(pipeline.resolve(*retained, *inserted));
    assert(table.release(*inserted));
    auto still_live = pipeline.enqueue(*retained, 7, 5, {});
    assert(still_live);
    assert(session.pump() == 1);
    auto result = session.consume(pipeline.resolve(*retained, *inserted).value_or(std::vector<LocalQuestionId>{}).front());
    (void)result;
    pipeline.close();
    session.close();
    table.close();
}
