// SPDX-License-Identifier: Apache-2.0

#include <array>
#include <cstddef>
#include <expected>
#include <span>
#include <utility>
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>
#include <variant>

#ifdef CX_CORE_MODULE_SIDE
import cx.core;
#else
#include <cx/core/error_report.hpp>
#include <cx/core/buffer.hpp>
#endif

namespace {

int g_failures = 0;

#define CX_CHECK(cond)                                                                             \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::cerr << "CHECK FAILED at line " << __LINE__ << ": " #cond "\n";                   \
            ++g_failures;                                                                          \
        }                                                                                          \
    } while (false)

void test_owning_identity_and_context_normalization() {
    std::string op_buf = "ConfigLoader::parse_port";
    std::string msg_buf = "port out of valid range";
    std::string path_buf = "server.port";

    auto ctx = cx::with_context(cx::Error::out_of_range(cx::CoreOperation::try_cast),
                                cx::ContextEntry{cx::ContextKey::item_index, 3});
    CX_CHECK(ctx.push_context(cx::ContextEntry{cx::ContextKey::limit, 65535}));

    cx::ErrorReport report(ctx, msg_buf, op_buf, path_buf);

    // Verify owning semantics by mutating and clearing caller buffers.
    op_buf = "mutated";
    msg_buf.clear();
    path_buf = "other";

    CX_CHECK(report.code() == "cx.core.out_of_range");
    CX_CHECK(report.domain() == "cx.core");
    CX_CHECK(report.error_code() == cx::ErrorCode::out_of_range);
    CX_CHECK(report.core_operation() == cx::CoreOperation::try_cast);
    CX_CHECK(report.source_operation() == "ConfigLoader::parse_port");
    CX_CHECK(report.message() == "port out of valid range");
    CX_CHECK(report.path() == "server.port");
    CX_CHECK(!report.context_truncated());
    CX_CHECK(report.context().frames().size() == 2);
    CX_CHECK(report.context().frames()[0] == (cx::ContextEntry{cx::ContextKey::item_index, 3}));
    CX_CHECK(report.context().frames()[1] == (cx::ContextEntry{cx::ContextKey::limit, 65535}));

    // Oversized ErrorContext (> 4 frames) normalizes cleanly while preserving truncation.
    cx::ErrorContext<cx::Error, 6> wide_ctx(cx::Error::overflow(cx::CoreOperation::try_add));
    for (std::uint64_t i = 0; i < 6; ++i) {
        CX_CHECK(wide_ctx.push_context(cx::ContextEntry{cx::ContextKey::attempt, i}));
    }
    CX_CHECK(!wide_ctx.truncated());

    cx::ErrorReport wide_report(wide_ctx);
    CX_CHECK(wide_report.source_operation() == "try_add");
    CX_CHECK(wide_report.context().frames().size() == 4);
    CX_CHECK(wide_report.context_truncated());
    CX_CHECK(wide_report.has_truncation());
}

void test_preserved_context_truncation_and_real_owner_failure() {
    cx::Buffer source = cx::Buffer::with_size(2);
    source.bytes()[0] = std::byte{42};
    auto retained = source.copy_slice(0, 1);
    CX_CHECK(retained && retained->bytes()[0] == std::byte{42});
    const auto failed = source.copy_slice(2, 1);
    CX_CHECK(!failed);
    if (failed || !retained) return;

    // The underlying real typed failure retains one frame but drops another.
    // Normalization to a larger context must not silently clear the lost frame.
    cx::ErrorContext<cx::Error, 1> narrow(failed.error());
    CX_CHECK(narrow.push_context({cx::ContextKey::byte_offset, 2}));
    CX_CHECK(!narrow.push_context({cx::ContextKey::limit, 2}));
    CX_CHECK(narrow.truncated());

    std::string path = "buffer.second";
    std::string target = "buffer.first";
    cx::ErrorReport report(narrow, "second copy failed", "copy_slice", path);
    CX_CHECK(report.context_truncated() && report.has_truncation());
    CX_CHECK(report.context().frames().size() == 1);
    CX_CHECK(report.context().frames()[0] == (cx::ContextEntry{cx::ContextKey::byte_offset, 2}));
    CX_CHECK(report.error_code() == cx::ErrorCode::out_of_range);
    CX_CHECK(report.record_side_effect("copy_slice",target,cx::SideEffectStatus::committed,"one byte"));
    CX_CHECK(report.add_cause(narrow,"actual slice cause"));
    CX_CHECK(report.causes().size()==1 && report.causes()[0].truncated());
    std::array<char, 128> output{};
    const auto printed = report.format_into(output);
    CX_CHECK(std::string_view(output.data(),printed.written).find("[truncated]") != std::string_view::npos);

    // Wrapping retains the original normalized loss marker and does not move
    // borrowed source paths or the successfully copied byte into the report.
    report.wrap(cx::Error::out_of_range(),"batch incomplete","copy_batch");
    CX_CHECK(report.causes().size()==2 && report.causes()[0].truncated() && report.causes()[1].truncated());
    CX_CHECK(!report.context_truncated() && report.has_truncation());
    path.clear(); target.clear(); source.clear();
    CX_CHECK(report.path()=="buffer.second");
    CX_CHECK(report.side_effects()[0].target=="buffer.first");
    CX_CHECK(retained->bytes()[0]==std::byte{42});
    const auto formatted=report.format_tree();
    CX_CHECK(formatted.find("buffer.second")!=std::string::npos);
    CX_CHECK(formatted.find("buffer.first")!=std::string::npos);
    CX_CHECK(formatted.find("truncated")!=std::string::npos);

    cx::ErrorReport normal(cx::Error::overflow());
    for (int i=0;i<4;++i) CX_CHECK(normal.push_context({cx::ContextKey::attempt,static_cast<std::uint64_t>(i)}));
    CX_CHECK(!normal.push_context({cx::ContextKey::attempt,4}));
    normal.wrap(cx::Error::out_of_range());
    CX_CHECK(normal.causes().size()==1 && normal.causes()[0].truncated());
    std::cout<<"instrumentation: real Buffer partial owner and range error preserved, nested truncation and cause markers after wrap\n";
}

void test_cause_chain_wrap_and_bounds() {
    cx::ReportLimits limits;
    limits.max_causes = 2;

    cx::ErrorReport report(cx::Error::division_by_zero(cx::CoreOperation::try_div),
                           "divisor was zero", "Ratio::compute", {}, limits);
    report.wrap(cx::Error::overflow(cx::CoreOperation::try_mul), "scaling failed",
                "Metrics::scale");

    CX_CHECK(report.code() == "cx.core.overflow");
    CX_CHECK(report.source_operation() == "Metrics::scale");
    CX_CHECK(report.message() == "scaling failed");
    CX_CHECK(report.causes().size() == 1);
    CX_CHECK(report.causes()[0].code() == "cx.core.division_by_zero");
    CX_CHECK(report.causes()[0].effective_operation() == "Ratio::compute");
    CX_CHECK(report.causes()[0].message == "divisor was zero");
    CX_CHECK(!report.cause_chain_truncated());

    CX_CHECK(report.add_cause(cx::Error::invalid_shift(cx::CoreOperation::try_shl),
                              "bit shift exceeded width"));
    CX_CHECK(report.causes().size() == 2);
    CX_CHECK(!report.cause_chain_truncated());

    // Exceeding max_causes marks truncation and tracks dropped count.
    CX_CHECK(!report.add_cause(cx::Error::out_of_range(cx::CoreOperation::slice),
                               "should be dropped"));
    CX_CHECK(report.causes().size() == 2);
    CX_CHECK(report.cause_chain_truncated());
    CX_CHECK(report.dropped_causes() == 1);

    // Wrapping when full evicts deepest cause at the back and keeps outer->inner order.
    report.wrap(cx::Error::out_of_range(cx::CoreOperation::bounded_make), "config rejected",
                "App::init");
    CX_CHECK(report.causes().size() == 2);
    CX_CHECK(report.causes()[0].code() == "cx.core.overflow");
    CX_CHECK(report.causes()[1].code() == "cx.core.division_by_zero");
    CX_CHECK(report.dropped_causes() == 2);
}

void test_typed_fields_and_bounds() {
    cx::ReportLimits limits;
    limits.max_fields = 4;

    cx::ErrorReport report(cx::Error::out_of_range(cx::CoreOperation::try_at),
                           "index out of bounds", "Table::lookup", {}, limits);

    CX_CHECK(report.set_field("nullable", nullptr));
    CX_CHECK(report.set_field("retryable", true));
    CX_CHECK(report.set_field("delta", -42));
    CX_CHECK(report.set_field("host", "db.internal"));

    // Updating an existing key replaces in place without consuming a new slot.
    CX_CHECK(report.set_field("delta", -7));
    CX_CHECK(report.fields().size() == 4);
    CX_CHECK(!report.fields_truncated());

    // Fifth distinct key hits max_fields.
    CX_CHECK(!report.set_field("capacity", std::uint64_t{1024}));
    CX_CHECK(report.fields_truncated());
    CX_CHECK(report.dropped_fields() == 1);

    const auto *nullable = report.find_field("nullable");
    CX_CHECK(nullable != nullptr && std::holds_alternative<std::monostate>(*nullable));

    const auto *retryable = report.find_field("retryable");
    CX_CHECK(retryable != nullptr && std::holds_alternative<bool>(*retryable) &&
             std::get<bool>(*retryable));

    const auto *delta = report.find_field("delta");
    CX_CHECK(delta != nullptr && std::holds_alternative<std::int64_t>(*delta) &&
             std::get<std::int64_t>(*delta) == -7);

    const auto *host = report.find_field("host");
    CX_CHECK(host != nullptr && std::holds_alternative<std::string>(*host) &&
             std::get<std::string>(*host) == "db.internal");

    CX_CHECK(report.find_field("missing") == nullptr);
}

void test_side_effects_and_bounds() {
    cx::ReportLimits limits;
    limits.max_side_effects = 2;

    cx::ErrorReport report(cx::Error::overflow(cx::CoreOperation::try_add),
                           "batch write aborted", "Wal::commit", {}, limits);

    CX_CHECK(report.record_side_effect("write_chunk", "/var/data/seg-001",
                                       cx::SideEffectStatus::committed, "4096 bytes"));
    CX_CHECK(report.record_side_effect("update_index", "idx.bin",
                                       cx::SideEffectStatus::rolled_back));
    CX_CHECK(!report.record_side_effect("flush_manifest", "manifest.json",
                                        cx::SideEffectStatus::rollback_failed));

    CX_CHECK(report.side_effects().size() == 2);
    CX_CHECK(report.side_effects_truncated());
    CX_CHECK(report.dropped_side_effects() == 1);
    CX_CHECK(report.side_effects()[0].status == cx::SideEffectStatus::committed);
    CX_CHECK(cx::side_effect_status_name(report.side_effects()[1].status) == "rolled_back");
}

void test_nested_tree_depth_and_accumulator() {
    cx::ErrorAccumulator acc;
    CX_CHECK(acc.add("z.limit", cx::Error::overflow(cx::CoreOperation::try_add)));
    CX_CHECK(acc.add("a.offset", cx::with_context(cx::Error::out_of_range(cx::CoreOperation::slice),
                                                  cx::ContextEntry{cx::ContextKey::byte_offset, 12})));
    CX_CHECK(acc.add("a.offset", cx::Error::invalid_shift(cx::CoreOperation::try_shl)));

    cx::ReportLimits limits;
    limits.max_depth = 3;
    limits.max_children = 4;

    auto built = cx::ErrorReport::from_accumulator(
        acc, cx::Error::out_of_range(cx::CoreOperation::bounded_make), "validation failed",
        "Validator::check", limits);
    CX_CHECK(built.has_value());

    cx::ErrorReport root = std::move(*built);
    CX_CHECK(root.children().size() == 3);
    // Deterministic path sort with stable insertion order on duplicate paths.
    CX_CHECK(root.children()[0].path() == "a.offset");
    CX_CHECK(root.children()[0].code() == "cx.core.out_of_range");
    CX_CHECK(root.children()[0].context().frames().size() == 1);
    CX_CHECK(root.children()[1].path() == "a.offset");
    CX_CHECK(root.children()[1].code() == "cx.core.invalid_shift");
    CX_CHECK(root.children()[2].path() == "z.limit");
    CX_CHECK(root.children()[2].code() == "cx.core.overflow");

    cx::Result<int> ok_res = 42;
    cx::Result<int> err_res = std::unexpected(cx::Error::division_by_zero(cx::CoreOperation::try_div));
    CX_CHECK(root.add_result("ok.field", ok_res));
    CX_CHECK(root.children().size() == 3);
    CX_CHECK(root.add_result("rate", err_res, "bad rate"));
    CX_CHECK(root.children().size() == 4);
    CX_CHECK(!root.children_truncated());

    // Exceeding max_children truncates.
    CX_CHECK(!root.add_child("extra", cx::Error::overflow()));
    CX_CHECK(root.children_truncated());
    CX_CHECK(root.dropped_children() == 1);
    CX_CHECK(root.total_errors() == 5);
    CX_CHECK(root.subtree_depth() == 2);

    // Enforce max_depth: root has max_depth=3, so a child subtree of depth 3 is rejected.
    cx::ErrorReport deep_l1(cx::Error::overflow());
    cx::ErrorReport deep_l2(cx::Error::overflow());
    CX_CHECK(deep_l2.add_child("leaf", cx::Error::out_of_range()));
    CX_CHECK(deep_l1.add_child("mid", std::move(deep_l2)));
    CX_CHECK(deep_l1.subtree_depth() == 3);

    cx::ErrorReport shallow_root(cx::Error::out_of_range(), "root", "Root::run", {}, limits);
    CX_CHECK(!shallow_root.add_child("too_deep", std::move(deep_l1)));
    CX_CHECK(shallow_root.children_truncated());

    // Empty accumulator produces nullopt.
    cx::ErrorAccumulator empty_acc;
    CX_CHECK(!cx::ErrorReport::from_accumulator(
                  empty_acc, cx::Error::out_of_range(cx::CoreOperation::bounded_make))
                  .has_value());
}

void test_formatting_and_truncation_markers() {
    cx::ErrorReport report(cx::Error::overflow(cx::CoreOperation::try_mul),
                           "budget overflow", "Planner::estimate", "plan.total");
    CX_CHECK(report.push_context(cx::ContextEntry{cx::ContextKey::attempt, 2}));
    CX_CHECK(report.set_field("unit", "bytes"));
    CX_CHECK(report.set_field("factor", 3.5));
    CX_CHECK(report.record_side_effect("reserve", "pool-a", cx::SideEffectStatus::partial));
    CX_CHECK(report.add_cause(cx::Error::out_of_range(cx::CoreOperation::try_cast),
                              "input exceeded 32-bit bound"));
    CX_CHECK(report.add_child("plan.items[0]", cx::Error::overflow(cx::CoreOperation::try_add),
                              "item overflow"));

    std::array<char, 512> large_buf{};
    const auto full = report.format_into(large_buf);
    CX_CHECK(full.written == full.required);
    const std::string_view formatted(large_buf.data(), full.written);
    CX_CHECK(formatted.find("cx.core.overflow") != std::string_view::npos);
    CX_CHECK(formatted.find("[op=Planner::estimate]") != std::string_view::npos);
    CX_CHECK(formatted.find("[path=plan.total]") != std::string_view::npos);
    CX_CHECK(formatted.find("attempt=2") != std::string_view::npos);
    CX_CHECK(formatted.find("budget overflow") != std::string_view::npos);

    // Small buffer writes only prefix without appending NUL or exceeding size.
    std::array<char, 10> small_buf{};
    small_buf.fill('#');
    const auto partial = report.format_into(small_buf);
    CX_CHECK(partial.written == 10);
    CX_CHECK(partial.required == full.required);
    CX_CHECK(std::string_view(small_buf.data(), 10) == "cx.core.ov");

    const auto zero = report.format_into(std::span<char>{});
    CX_CHECK(zero.written == 0);
    CX_CHECK(zero.required == full.required);

    const std::string tree = report.format_tree();
    CX_CHECK(tree.find("fields:") != std::string::npos);
    CX_CHECK(tree.find("unit = \"bytes\"") != std::string::npos);
    CX_CHECK(tree.find("side_effects:") != std::string::npos);
    CX_CHECK(tree.find("[partial] reserve pool-a") != std::string::npos);
    CX_CHECK(tree.find("causes:") != std::string::npos);
    CX_CHECK(tree.find("children:") != std::string::npos);
    CX_CHECK(tree.find("[plan.items[0]] cx.core.overflow") != std::string::npos);
}

} // namespace

int main() {
    {
        cx::ErrorReport report(cx::Error::overflow(cx::CoreOperation::try_add),"sensitive message","private operation","/private/path");
        CX_CHECK(report.record_side_effect("private action","private resource",cx::SideEffectStatus::partial,"private detail"));
        CX_CHECK(report.add_cause(cx::Error::out_of_range(),"private cause"));
        CX_CHECK(report.add_child("private child",cx::Error::division_by_zero()));
        char redacted[256]{};
        auto result=report.format_public_into(redacted);
        std::string_view safe(redacted,result.written);
        CX_CHECK(safe=="cx.core.overflow [op=try_add]\neffect partial\ncause cx.core.out_of_range\nchild cx.core.division_by_zero\n");
        CX_CHECK(result.required==result.written);
        auto short_result=report.format_public_into(std::span(redacted).first(9));
        CX_CHECK(short_result.written==9 && short_result.required==result.required);
    }
    test_owning_identity_and_context_normalization();
    test_preserved_context_truncation_and_real_owner_failure();
    test_cause_chain_wrap_and_bounds();
    test_typed_fields_and_bounds();
    test_side_effects_and_bounds();
    test_nested_tree_depth_and_accumulator();
    test_formatting_and_truncation_markers();

    if (g_failures != 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
