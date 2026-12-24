// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_standard_export_payload.hpp>

#include <cstdio>
#include <cstdlib>
#include <expected>
#include <memory>
#include <stop_token>
#include <vector>

namespace {
using namespace cx::model::capnp::rpc;
using namespace cx::model::capnp::rpc::standard;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "Line %d: %s\n", line, expression);
        std::abort();
    }
}
#define CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

template<class T>
void check_error(const std::expected<T, Error>& result, ErrorCode code) {
    CHECK(!result);
    CHECK(result.error().code == code);
}

class TestCapability final : public Capability {
    int& destroyed_;
public:
    explicit TestCapability(int& destroyed) : destroyed_(destroyed) {}
    ~TestCapability() override { ++destroyed_; }
    std::expected<::cx::Buffer, Error> call(std::uint64_t, std::uint16_t,
        ::cx::Bytes, std::stop_token) override {
        return std::unexpected(Error{ErrorCode::unsupported_method, "No methods"});
    }
};

void export_and_finish_lifecycle() {
    int destroyed = 0;
    CapabilityTable table(4);
    auto boot = table.insert(std::make_shared<TestCapability>(destroyed));
    auto cap1 = table.insert(std::make_shared<TestCapability>(destroyed));
    auto cap2 = table.insert(std::make_shared<TestCapability>(destroyed));
    auto cap3 = table.insert(std::make_shared<TestCapability>(destroyed));
    CHECK(boot && cap1 && cap2 && cap3);

    CapabilityRefs refs(table, 4, 4);
    auto boot_ref = refs.export_capability(1, *boot);
    CHECK(boot_ref);
    CHECK(table.release(*boot));

    PayloadExporter exporter(refs, PayloadExporter::Limits{1});
    const std::vector<CapabilityId> caps{*cap1, *cap2};
    auto payload = exporter.export_payload(10, ::cx::Buffer{}, caps);
    CHECK(payload);
    CHECK(!payload->content_is_capability);
    CHECK(payload->capability_index == 0);
    CHECK(payload->capabilities.size() == 2);
    CHECK(payload->capabilities[0].kind == CapabilityKind::sender_hosted);
    CHECK(payload->capabilities[0].id == 2);
    CHECK(payload->capabilities[0].pointer_fields.empty());
    CHECK(payload->capabilities[1].kind == CapabilityKind::sender_hosted);
    CHECK(payload->capabilities[1].id == 3);
    CHECK(payload->capabilities[1].pointer_fields.empty());

    auto ref1 = exporter.lookup_export(*cap1);
    auto ref2 = exporter.lookup_export(*cap2);
    CHECK(ref1 && ref2);
    CHECK(refs.reference_count(*ref1).value() == 1);
    CHECK(refs.reference_count(*ref2).value() == 1);
    CHECK(refs.export_count() == 3);
    CHECK(exporter.pending_question_count() == 1);

    CHECK(table.release(*cap1));
    CHECK(table.release(*cap2));
    CHECK(destroyed == 0);

    CHECK(exporter.finish(Finish{.question = 10, .release_result_caps = true}));
    CHECK(destroyed == 2);
    CHECK(exporter.pending_question_count() == 0);
    CHECK(exporter.tracked_export_count() == 0);
    CHECK(refs.export_count() == 1);
    check_error(table.resolve(*cap1), ErrorCode::invalid_capability);
    check_error(table.resolve(*cap2), ErrorCode::invalid_capability);
    check_error(exporter.lookup_export(*cap1), ErrorCode::invalid_capability);

    const std::vector<CapabilityId> keep_caps{*cap3};
    auto kept_payload = exporter.export_payload(11, ::cx::Buffer{}, keep_caps);
    CHECK(kept_payload);
    auto ref3 = exporter.lookup_export(*cap3);
    CHECK(ref3);
    CHECK(refs.reference_count(*ref3).value() == 1);
    CHECK(table.release(*cap3));
    CHECK(destroyed == 2);

    CHECK(exporter.finish(Finish{.question = 11, .release_result_caps = false}));
    CHECK(exporter.pending_question_count() == 0);
    CHECK(destroyed == 2);
    CHECK(refs.reference_count(*ref3).value() == 1);

    exporter.close();
    CHECK(destroyed == 2);
    CHECK(refs.release(*ref3, 1));
    CHECK(destroyed == 3);
    CHECK(refs.release(*boot_ref, 1));
    CHECK(destroyed == 4);
}

void stable_repeated_refs_and_generations() {
    int destroyed = 0;
    CapabilityTable table(2);
    auto cap1 = table.insert(std::make_shared<TestCapability>(destroyed));
    auto cap2 = table.insert(std::make_shared<TestCapability>(destroyed));
    CHECK(cap1 && cap2);

    CapabilityRefs refs(table, 4, 4);
    PayloadExporter exporter(refs, PayloadExporter::Limits{2});

    const std::vector<CapabilityId> first_caps{*cap1, *cap2, *cap1};
    auto p1 = exporter.export_payload(1, ::cx::Buffer{}, first_caps);
    CHECK(p1);
    CHECK(p1->capabilities.size() == 3);
    CHECK(p1->capabilities[0].id == 2);
    CHECK(p1->capabilities[1].id == 3);
    CHECK(p1->capabilities[2].id == 2);

    auto ref1 = exporter.lookup_export(*cap1);
    auto ref2 = exporter.lookup_export(*cap2);
    CHECK(ref1 && ref2);
    CHECK(refs.reference_count(*ref1).value() == 2);
    CHECK(refs.reference_count(*ref2).value() == 1);
    CHECK(refs.export_count() == 2);

    auto p2 = exporter.export_capability_payload(2, *cap1);
    CHECK(p2);
    CHECK(p2->content_is_capability);
    CHECK(p2->capability_index == 0);
    CHECK(p2->capabilities.size() == 1);
    CHECK(p2->capabilities[0].kind == CapabilityKind::sender_hosted);
    CHECK(p2->capabilities[0].id == 2);
    CHECK(refs.reference_count(*ref1).value() == 3);

    CHECK(table.release(*cap1));
    CHECK(table.release(*cap2));
    CHECK(destroyed == 0);

    CHECK(exporter.finish(Finish{.question = 1, .release_result_caps = true}));
    CHECK(destroyed == 1);
    CHECK(refs.reference_count(*ref1).value() == 1);
    CHECK(exporter.lookup_export(*cap1).value() == *ref1);
    check_error(exporter.lookup_export(*cap2), ErrorCode::invalid_capability);

    CHECK(exporter.finish(Finish{.question = 2, .release_result_caps = true}));
    CHECK(destroyed == 2);
    CHECK(refs.export_count() == 0);

    auto cap1_reused = table.insert(std::make_shared<TestCapability>(destroyed));
    CHECK(cap1_reused);
    CHECK(cap1_reused->slot == cap1->slot);
    CHECK(cap1_reused->generation != cap1->generation);

    const std::vector<CapabilityId> stale{*cap1};
    check_error(exporter.export_payload(3, ::cx::Buffer{}, stale), ErrorCode::invalid_capability);

    const std::vector<CapabilityId> fresh{*cap1_reused};
    auto p3 = exporter.export_payload(3, ::cx::Buffer{}, fresh);
    CHECK(p3);
    CHECK(p3->capabilities.size() == 1);
    CHECK(p3->capabilities[0].id != ref1->id);
    auto ref_reused = exporter.lookup_export(*cap1_reused);
    CHECK(ref_reused);
    CHECK(ref_reused->generation != ref1->generation);
    CHECK(refs.reference_count(*ref_reused).value() == 1);

    CHECK(table.release(*cap1_reused));
    CHECK(exporter.finish(Finish{.question = 3, .release_result_caps = true}));
    CHECK(destroyed == 3);
}

void explicit_wire_ids_and_conflicts() {
    int destroyed = 0;
    CapabilityTable table(3);
    auto cap1 = table.insert(std::make_shared<TestCapability>(destroyed));
    auto cap2 = table.insert(std::make_shared<TestCapability>(destroyed));
    auto ext = table.insert(std::make_shared<TestCapability>(destroyed));
    CHECK(cap1 && cap2 && ext);

    CapabilityRefs refs(table, 4, 4);
    auto ext_ref = refs.export_capability(1, *ext);
    CHECK(ext_ref);
    CHECK(table.release(*ext));

    PayloadExporter exporter(refs, PayloadExporter::Limits{2});
    const std::vector<PayloadExporter::ExplicitBinding> bindings{
        {10, *cap1},
        {20, *cap2},
        {10, *cap1},
    };
    auto payload = exporter.export_payload_with_ids(1, ::cx::Buffer{}, bindings);
    CHECK(payload);
    CHECK(payload->capabilities.size() == 3);
    CHECK(payload->capabilities[0].id == 10);
    CHECK(payload->capabilities[1].id == 20);
    CHECK(payload->capabilities[2].id == 10);

    auto ref1 = exporter.lookup_export(*cap1);
    auto ref2 = exporter.lookup_export(*cap2);
    CHECK(ref1 && ref2);
    CHECK(refs.reference_count(*ref1).value() == 2);
    CHECK(refs.reference_count(*ref2).value() == 1);

    const std::vector<PayloadExporter::ExplicitBinding> mismatched_id{{11, *cap1}};
    check_error(exporter.export_payload_with_ids(2, ::cx::Buffer{}, mismatched_id),
                ErrorCode::invalid_capability);

    const std::vector<PayloadExporter::ExplicitBinding> colliding_id{{10, *cap2}};
    check_error(exporter.export_payload_with_ids(2, ::cx::Buffer{}, colliding_id),
                ErrorCode::invalid_capability);

    CHECK(refs.reference_count(*ref1).value() == 2);
    CHECK(refs.reference_count(*ref2).value() == 1);

    auto adopted = exporter.export_capability_payload_with_id(2, {1, *ext});
    CHECK(adopted);
    CHECK(adopted->content_is_capability);
    CHECK(adopted->capabilities.size() == 1);
    CHECK(adopted->capabilities[0].id == 1);
    CHECK(refs.reference_count(*ext_ref).value() == 2);

    CHECK(exporter.finish(Finish{.question = 2, .release_result_caps = true}));
    CHECK(refs.reference_count(*ext_ref).value() == 1);
    CHECK(destroyed == 0);

    CHECK(table.release(*cap1));
    CHECK(table.release(*cap2));
    CHECK(exporter.finish(Finish{.question = 1, .release_result_caps = true}));
    CHECK(destroyed == 2);
    CHECK(refs.release(*ext_ref, 1));
    CHECK(destroyed == 3);
}

void transactional_rollback_on_partial_construction() {
    int destroyed = 0;
    CapabilityTable table(3);
    auto cap1 = table.insert(std::make_shared<TestCapability>(destroyed));
    auto cap2 = table.insert(std::make_shared<TestCapability>(destroyed));
    auto cap3 = table.insert(std::make_shared<TestCapability>(destroyed));
    CHECK(cap1 && cap2 && cap3);

    CapabilityRefs refs(table, 0, 2);
    PayloadExporter exporter(refs, PayloadExporter::Limits{5});

    const std::vector<CapabilityId> q1_caps{*cap1};
    CHECK(exporter.export_payload(1, ::cx::Buffer{}, q1_caps));
    auto ref1 = exporter.lookup_export(*cap1);
    CHECK(ref1);
    CHECK(refs.reference_count(*ref1).value() == 1);

    const CapabilityId bad_cap{99, 1};
    const std::vector<CapabilityId> partial_invalid{*cap1, *cap2, *cap2, bad_cap};
    check_error(exporter.export_payload(2, ::cx::Buffer{}, partial_invalid),
                ErrorCode::invalid_capability);
    CHECK(refs.reference_count(*ref1).value() == 1);
    CHECK(refs.export_count() == 1);
    CHECK(exporter.pending_question_count() == 1);
    CHECK(exporter.tracked_export_count() == 1);
    check_error(exporter.lookup_export(*cap2), ErrorCode::invalid_capability);
    CHECK(table.release(*cap2));
    CHECK(destroyed == 1);

    auto cap2_fresh = table.insert(std::make_shared<TestCapability>(destroyed));
    CHECK(cap2_fresh);
    const std::vector<CapabilityId> over_limit{*cap2_fresh, *cap3};
    check_error(exporter.export_payload(2, ::cx::Buffer{}, over_limit), ErrorCode::limit);
    CHECK(refs.export_count() == 1);
    CHECK(exporter.pending_question_count() == 1);
    CHECK(exporter.tracked_export_count() == 1);
    check_error(exporter.lookup_export(*cap2_fresh), ErrorCode::invalid_capability);

    const std::vector<CapabilityId> retry_ok{*cap2_fresh, *cap2_fresh};
    auto retried = exporter.export_payload(2, ::cx::Buffer{}, retry_ok);
    CHECK(retried);
    CHECK(retried->capabilities[0].id == 6);
    CHECK(retried->capabilities[1].id == 6);
    auto ref2 = exporter.lookup_export(*cap2_fresh);
    CHECK(ref2);
    CHECK(refs.reference_count(*ref2).value() == 2);

    check_error(exporter.export_payload(2, ::cx::Buffer{}, {*cap1}), ErrorCode::failed);
    CHECK(refs.reference_count(*ref1).value() == 1);

    const std::vector<PayloadExporter::ExplicitBinding> explicit_partial{
        {50, *cap3},
        {51, bad_cap},
    };
    check_error(exporter.export_payload_with_ids(3, ::cx::Buffer{}, explicit_partial),
                ErrorCode::invalid_capability);
    check_error(exporter.lookup_export(*cap3), ErrorCode::invalid_capability);
    check_error(refs.lookup(ReferenceDirection::export_, 50), ErrorCode::invalid_capability);
    CHECK(refs.export_count() == 2);

    CHECK(table.release(*cap1));
    CHECK(table.release(*cap2_fresh));
    CHECK(table.release(*cap3));
    CHECK(destroyed == 2);
    CHECK(exporter.finish(Finish{.question = 1, .release_result_caps = true}));
    CHECK(exporter.finish(Finish{.question = 2, .release_result_caps = true}));
    CHECK(destroyed == 4);
}

void close_destructor_and_external_release() {
    int destroyed = 0;
    CapabilityTable table(3);
    auto cap1 = table.insert(std::make_shared<TestCapability>(destroyed));
    auto cap2 = table.insert(std::make_shared<TestCapability>(destroyed));
    auto cap3 = table.insert(std::make_shared<TestCapability>(destroyed));
    CHECK(cap1 && cap2 && cap3);

    CapabilityRefs refs(table, 4, 4);
    {
        PayloadExporter exporter(refs, PayloadExporter::Limits{1});
        CHECK(exporter.export_payload(1, ::cx::Buffer{}, {}));
        CHECK(exporter.pending_question_count() == 0);
        CHECK(exporter.finish(Finish{.question = 1, .release_result_caps = true}));

        const std::vector<CapabilityId> q2_caps{*cap1};
        CHECK(exporter.export_payload(2, ::cx::Buffer{}, q2_caps));
        auto ref1 = exporter.lookup_export(*cap1);
        CHECK(ref1);

        CHECK(refs.release(*ref1, 1));
        const std::vector<CapabilityId> q3_caps{*cap1};
        auto q3_payload = exporter.export_payload(3, ::cx::Buffer{}, q3_caps);
        CHECK(q3_payload);
        CHECK(q3_payload->capabilities[0].id != ref1->id);

        check_error(exporter.finish(Finish{.question = 2, .release_result_caps = true}),
                    ErrorCode::invalid_capability);
        CHECK(exporter.pending_question_count() == 1);

        const std::vector<CapabilityId> q4_caps{*cap2};
        CHECK(exporter.export_payload(4, ::cx::Buffer{}, q4_caps));
        auto ref2 = exporter.lookup_export(*cap2);
        CHECK(ref2);
        CHECK(exporter.finish(Finish{.question = 4, .release_result_caps = false}));

        const std::vector<CapabilityId> q5_caps{*cap3};
        CHECK(exporter.export_payload(5, ::cx::Buffer{}, q5_caps));

        CHECK(table.release(*cap1));
        CHECK(table.release(*cap2));
        CHECK(table.release(*cap3));
        CHECK(destroyed == 0);

        exporter.close();
        CHECK(exporter.closed());
        CHECK(exporter.pending_question_count() == 0);
        CHECK(exporter.tracked_export_count() == 0);
        CHECK(destroyed == 2);
        CHECK(refs.reference_count(*ref2).value() == 1);

        exporter.close();
        check_error(exporter.export_payload(6, ::cx::Buffer{}, {}), ErrorCode::closed);
        check_error(exporter.finish(Finish{.question = 5, .release_result_caps = true}),
                    ErrorCode::closed);
        check_error(exporter.lookup_export(*cap2), ErrorCode::closed);
        CHECK(refs.release(*ref2, 1));
        CHECK(destroyed == 3);
    }

    auto cap4 = table.insert(std::make_shared<TestCapability>(destroyed));
    CHECK(cap4);
    {
        PayloadExporter exporter(refs);
        CHECK(exporter.export_capability_payload(1, *cap4));
        CHECK(table.release(*cap4));
        CHECK(destroyed == 3);
    }
    CHECK(destroyed == 4);

    auto cap5 = table.insert(std::make_shared<TestCapability>(destroyed));
    CHECK(cap5);
    PayloadExporter exporter(refs);
    CHECK(exporter.export_capability_payload(1, *cap5));
    CHECK(table.release(*cap5));
    table.close();
    CHECK(destroyed == 5);
    exporter.close();
    CHECK(exporter.closed());
    CHECK(exporter.pending_question_count() == 0);
}

} // namespace

int main() {
    export_and_finish_lifecycle();
    stable_repeated_refs_and_generations();
    explicit_wire_ids_and_conflicts();
    transactional_rollback_on_partial_construction();
    close_destructor_and_external_release();
    return 0;
}
