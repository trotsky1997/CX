// SPDX-License-Identifier: Apache-2.0
#include <cx/fs/file_transaction.hpp>

#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

class ExplicitTempDir {
    std::filesystem::path root_;

  public:
    ExplicitTempDir() {
        static std::atomic<std::uint64_t> counter{0};
        const std::uint64_t pid = cx::fs::detail::atomic_process_id();
        const std::uint64_t seq = counter.fetch_add(1, std::memory_order_relaxed);
        root_ = std::filesystem::temp_directory_path() /
                ("cx-file-transaction-test-" + std::to_string(pid) + "-" +
                 std::to_string(seq));
        std::filesystem::remove_all(root_);
        const bool created = std::filesystem::create_directories(root_);
        assert(created);
    }

    ~ExplicitTempDir() {
        std::error_code ec;
        std::filesystem::remove_all(root_, ec);
    }

    ExplicitTempDir(const ExplicitTempDir &) = delete;
    ExplicitTempDir &operator=(const ExplicitTempDir &) = delete;

    [[nodiscard]] const std::filesystem::path &path() const noexcept { return root_; }
};

[[nodiscard]] cx::fs::Path to_cx_path(const std::filesystem::path &p) {
    auto res = cx::fs::Path::native(p);
    assert(res.has_value());
    return std::move(*res);
}

void write_seed_file(const std::filesystem::path &p, std::string_view content) {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    assert(out.is_open());
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    out.flush();
    out.close();
    assert(out.good());
}

[[nodiscard]] std::string read_file_bytes(const std::filesystem::path &p) {
    std::ifstream in(p, std::ios::binary);
    assert(in.is_open());
    return std::string(std::istreambuf_iterator<char>(in),
                       std::istreambuf_iterator<char>());
}

void test_successful_multi_file_commit() {
    ExplicitTempDir dir;
    const auto dest_a = dir.path() / "alpha.txt";
    const auto dest_b = dir.path() / "beta.bin";
    const auto dest_c = dir.path() / "empty.dat";
    write_seed_file(dest_a, "old-alpha");

    const std::vector<std::byte> binary_payload{
        std::byte{0x00}, std::byte{0x41}, std::byte{0xFF}, std::byte{0x00},
    };

    cx::fs::FileTransaction tx;
    assert(tx.state() == cx::fs::TransactionState::building);

    auto idx0 = tx.add(to_cx_path(dest_a), "new-alpha");
    auto idx1 = tx.add(to_cx_path(dest_b), binary_payload);
    auto idx2 = tx.add(to_cx_path(dest_c), std::string_view{});
    assert(idx0 && *idx0 == 0);
    assert(idx1 && *idx1 == 1);
    assert(idx2 && *idx2 == 2);
    assert(tx.entry_count() == 3);

    auto prep = tx.prepare();
    assert(prep.has_value());
    assert(tx.state() == cx::fs::TransactionState::prepared);
    assert(prep->total_entries == 3);
    assert(prep->prepared_count == 3);
    assert(prep->committed_count == 0);
    assert(prep->uncommitted_count == 3);

    // Before commit: staging files exist, destinations are untouched.
    for (const auto &entry : prep->entries) {
        assert(entry.status == cx::fs::TransactionEntryStatus::prepared);
        assert(entry.staging_path.has_value());
        assert(std::filesystem::exists(entry.staging_path->native()));
    }
    assert(read_file_bytes(dest_a) == "old-alpha");
    assert(!std::filesystem::exists(dest_b));
    assert(!std::filesystem::exists(dest_c));

    auto com = tx.commit();
    assert(com.has_value());
    assert(tx.state() == cx::fs::TransactionState::committed);
    assert(com->committed_count == 3);
    assert(com->uncommitted_count == 0);
    assert(com->cleaned_temp_count == 0);
    assert(com->cleanup_failure_count == 0);
    assert(!com->failed_index.has_value());

    for (const auto &entry : com->entries) {
        assert(entry.status == cx::fs::TransactionEntryStatus::committed);
        assert(entry.staging_path.has_value());
        assert(!std::filesystem::exists(entry.staging_path->native()));
    }

    assert(read_file_bytes(dest_a) == "new-alpha");
    const std::string read_b = read_file_bytes(dest_b);
    assert(read_b.size() == binary_payload.size());
    for (std::size_t i = 0; i < binary_payload.size(); ++i) {
        assert(static_cast<std::byte>(read_b[i]) == binary_payload[i]);
    }
    assert(read_file_bytes(dest_c).empty());

    // Post-commit state transitions must fail cleanly.
    auto post_add = tx.add(to_cx_path(dir.path() / "late.txt"), "x");
    assert(!post_add && post_add.error().operation == cx::fs::TransactionOperation::invalid_state);
    auto post_cancel = tx.cancel();
    assert(!post_cancel &&
           post_cancel.error().operation == cx::fs::TransactionOperation::invalid_state);
    auto post_commit = tx.commit();
    assert(!post_commit &&
           post_commit.error().operation == cx::fs::TransactionOperation::invalid_state);
}

void test_cancellation_before_commit_cleans_only_owned_temps() {
    ExplicitTempDir dir;
    const auto dest_a = dir.path() / "a.txt";
    const auto dest_b = dir.path() / "b.txt";
    const auto unrelated_tmp = dir.path() / "unrelated.tmp";
    const auto unrelated_cx_tmp = dir.path() / "a.txt.cx-atomic-999999-999999.tmp";
    write_seed_file(dest_a, "original-a");
    write_seed_file(unrelated_tmp, "keep-me");
    write_seed_file(unrelated_cx_tmp, "keep-me-too");

    cx::fs::FileTransaction tx;
    assert(tx.add(to_cx_path(dest_a), "replaced-a").has_value());
    assert(tx.add(to_cx_path(dest_b), "created-b").has_value());

    auto prep = tx.prepare();
    assert(prep.has_value());
    assert(std::filesystem::exists(prep->entries[0].staging_path->native()));
    assert(std::filesystem::exists(prep->entries[1].staging_path->native()));

    auto cancelled = tx.cancel();
    assert(cancelled.has_value());
    assert(tx.state() == cx::fs::TransactionState::cancelled);
    assert(cancelled->state == cx::fs::TransactionState::cancelled);
    assert(cancelled->total_entries == 2);
    assert(cancelled->committed_count == 0);
    assert(cancelled->uncommitted_count == 2);
    assert(cancelled->cleaned_temp_count == 2);
    assert(cancelled->cleanup_failure_count == 0);

    for (const auto &entry : cancelled->entries) {
        assert(entry.status == cx::fs::TransactionEntryStatus::cancelled);
        assert(entry.temp_cleaned);
        assert(!std::filesystem::exists(entry.staging_path->native()));
    }

    assert(read_file_bytes(dest_a) == "original-a");
    assert(!std::filesystem::exists(dest_b));
    assert(read_file_bytes(unrelated_tmp) == "keep-me");
    assert(read_file_bytes(unrelated_cx_tmp) == "keep-me-too");

    auto commit_after_cancel = tx.commit();
    assert(!commit_after_cancel);
    assert(commit_after_cancel.error().operation == cx::fs::TransactionOperation::invalid_state);
}

void test_destructor_cleans_prepared_temps_on_drop() {
    ExplicitTempDir dir;
    const auto dest_a = dir.path() / "drop_a.txt";
    const auto dest_b = dir.path() / "drop_b.txt";
    std::filesystem::path staged_a;
    std::filesystem::path staged_b;

    {
        cx::fs::FileTransaction tx;
        assert(tx.add(to_cx_path(dest_a), "1").has_value());
        assert(tx.add(to_cx_path(dest_b), "2").has_value());
        auto prep = tx.prepare();
        assert(prep.has_value());
        staged_a = prep->entries[0].staging_path->native();
        staged_b = prep->entries[1].staging_path->native();
        assert(std::filesystem::exists(staged_a));
        assert(std::filesystem::exists(staged_b));
    }

    assert(!std::filesystem::exists(staged_a));
    assert(!std::filesystem::exists(staged_b));
    assert(!std::filesystem::exists(dest_a));
    assert(!std::filesystem::exists(dest_b));
}

void test_prepare_failure_cleans_already_staged_temps() {
    ExplicitTempDir dir;
    const auto dest_ok = dir.path() / "ok.txt";
    const auto dest_bad = dir.path() / "missing_parent" / "bad.txt";
    const auto dest_after = dir.path() / "after.txt";
    const auto unrelated = dir.path() / "ok.txt.cx-atomic-0-0.tmp";
    write_seed_file(unrelated, "unrelated");

    cx::fs::FileTransaction tx;
    assert(tx.add(to_cx_path(dest_ok), "first").has_value());
    assert(tx.add(to_cx_path(dest_bad), "second").has_value());
    assert(tx.add(to_cx_path(dest_after), "third").has_value());

    auto prep = tx.prepare();
    assert(!prep.has_value());
    assert(tx.state() == cx::fs::TransactionState::failed);

    const auto &err = prep.error();
    assert(err.operation == cx::fs::TransactionOperation::temp_open);
    assert(err.entry_index.has_value() && *err.entry_index == 1);
    assert(err.report.state == cx::fs::TransactionState::failed);
    assert(err.report.failed_index.has_value() && *err.report.failed_index == 1);
    assert(err.report.committed_count == 0);
    assert(err.report.cleaned_temp_count == 1);
    assert(err.report.cleanup_failure_count == 0);

    assert(err.report.entries[0].status == cx::fs::TransactionEntryStatus::prepared);
    assert(err.report.entries[0].temp_cleaned);
    assert(!std::filesystem::exists(err.report.entries[0].staging_path->native()));

    assert(err.report.entries[1].status == cx::fs::TransactionEntryStatus::stage_failed);
    assert(!err.report.entries[1].temp_cleaned);
    assert(!std::filesystem::exists(err.report.entries[1].staging_path->native()));

    assert(err.report.entries[2].status == cx::fs::TransactionEntryStatus::aborted);
    assert(!err.report.entries[2].staging_path.has_value());

    assert(!std::filesystem::exists(dest_ok));
    assert(!std::filesystem::exists(dest_after));
    assert(read_file_bytes(unrelated) == "unrelated");
}

void test_partial_commit_failure_reports_and_cleans_remaining_temps() {
    ExplicitTempDir dir;
    const auto dest_ok = dir.path() / "first.txt";
    const auto dest_dir_blocker = dir.path() / "blocker_dir";
    const auto blocker_sentinel = dest_dir_blocker / "keep.txt";
    const auto dest_after = dir.path() / "third.txt";
    const auto unrelated = dir.path() / "third.txt.cx-atomic-0-0.tmp";

    assert(std::filesystem::create_directories(dest_dir_blocker));
    write_seed_file(blocker_sentinel, "directory-sentinel");
    write_seed_file(unrelated, "unrelated-temp");

    cx::fs::FileTransaction tx;
    assert(tx.add(to_cx_path(dest_ok), "committed-first").has_value());
    assert(tx.add(to_cx_path(dest_dir_blocker), "cannot-replace-dir").has_value());
    assert(tx.add(to_cx_path(dest_after), "never-committed").has_value());

    auto prep = tx.prepare();
    assert(prep.has_value());
    assert(prep->prepared_count == 3);

    auto com = tx.commit();
    assert(!com.has_value());
    assert(tx.state() == cx::fs::TransactionState::failed);

    const auto &err = com.error();
    assert(err.operation == cx::fs::TransactionOperation::commit);
    assert(err.entry_index.has_value() && *err.entry_index == 1);
    assert(err.native_error.has_value());
    assert(err.native_error->operation_id() ==
           cx::fs::detail::AtomicNativeOperation::replace);

    const auto &report = err.report;
    assert(report.state == cx::fs::TransactionState::failed);
    assert(report.total_entries == 3);
    assert(report.committed_count == 1);
    assert(report.uncommitted_count == 2);
    assert(report.failed_index.has_value() && *report.failed_index == 1);
    assert(report.cleaned_temp_count == 2);
    assert(report.cleanup_failure_count == 0);

    // Entry 0 committed and remains at its destination.
    assert(report.entries[0].status == cx::fs::TransactionEntryStatus::committed);
    assert(!report.entries[0].temp_cleaned);
    assert(read_file_bytes(dest_ok) == "committed-first");
    assert(!std::filesystem::exists(report.entries[0].staging_path->native()));

    // Entry 1 failed commit; its staged temp was cleaned and blocker directory stayed intact.
    assert(report.entries[1].status == cx::fs::TransactionEntryStatus::commit_failed);
    assert(report.entries[1].native_error.has_value());
    assert(report.entries[1].temp_cleaned);
    assert(!std::filesystem::exists(report.entries[1].staging_path->native()));
    assert(read_file_bytes(blocker_sentinel) == "directory-sentinel");

    // Entry 2 was aborted; its staged temp was cleaned and destination was not created.
    assert(report.entries[2].status == cx::fs::TransactionEntryStatus::aborted);
    assert(report.entries[2].temp_cleaned);
    assert(!std::filesystem::exists(report.entries[2].staging_path->native()));
    assert(!std::filesystem::exists(dest_after));

    // Unrelated temp file outside this transaction's ownership remains untouched.
    assert(read_file_bytes(unrelated) == "unrelated-temp");
}

void test_validation_empty_and_move_semantics() {
    ExplicitTempDir dir;

    // Invalid and duplicate destination checks.
    {
        cx::fs::FileTransaction tx;
        auto empty_res = tx.add(to_cx_path(std::filesystem::path{}), "x");
        assert(!empty_res &&
               empty_res.error().operation == cx::fs::TransactionOperation::invalid_destination);

        auto dot_res = tx.add(to_cx_path(dir.path() / "."), "x");
        assert(!dot_res &&
               dot_res.error().operation == cx::fs::TransactionOperation::invalid_destination);

        const auto target = dir.path() / "dup.txt";
        assert(tx.add(to_cx_path(target), "first").has_value());

        auto dup_exact = tx.add(to_cx_path(target), "second");
        assert(!dup_exact &&
               dup_exact.error().operation == cx::fs::TransactionOperation::duplicate_destination);

        auto dup_norm = tx.add(to_cx_path(dir.path() / "." / "dup.txt"), "third");
        assert(!dup_norm &&
               dup_norm.error().operation == cx::fs::TransactionOperation::duplicate_destination);
    }

    // Empty transaction succeeds cleanly.
    {
        cx::fs::FileTransaction empty_tx;
        auto prep = empty_tx.prepare();
        assert(prep.has_value() && prep->total_entries == 0);
        auto com = empty_tx.commit();
        assert(com.has_value() && com->committed_count == 0);
    }

    // Move construction / move assignment transfers staging ownership.
    {
        const auto dest_m = dir.path() / "moved.txt";
        cx::fs::FileTransaction moved_to;
        {
            cx::fs::FileTransaction src;
            assert(src.add(to_cx_path(dest_m), "moved-body").has_value());
            assert(src.prepare().has_value());

            cx::fs::FileTransaction mid(std::move(src));
            assert(src.entry_count() == 0);
            moved_to = std::move(mid);
            assert(mid.entry_count() == 0);
        }
        assert(!std::filesystem::exists(dest_m));
        auto com = moved_to.commit();
        assert(com.has_value() && com->committed_count == 1);
        assert(read_file_bytes(dest_m) == "moved-body");
    }
}

} // namespace

int main() {
    test_successful_multi_file_commit();
    test_cancellation_before_commit_cleans_only_owned_temps();
    test_destructor_cleans_prepared_temps_on_drop();
    test_prepare_failure_cleans_already_staged_temps();
    test_partial_commit_failure_reports_and_cleans_remaining_temps();
    test_validation_empty_and_move_semantics();
    return 0;
}
