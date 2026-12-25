// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "catalog_http_local_data.hpp"
#include <memory>
#include <optional>
#include <cstdint>
namespace cx_index_local {
// Request-local, noncopyable SQLite transaction. Its selected snapshot is
// fixed at open and all later projection reads use that same transaction.
struct SqliteSnapshot {
    std::string id;
    std::string current_json;
};
struct PackageQuery {
    std::string query,provider,registry,name,sort="relevance";
    std::uint32_t limit=25;
    // The caller supplies the same explicit snapshot for every cursor page.
    std::optional<std::string> cursor;
};
struct SqlitePackagePage {
    std::string id,json;
};
struct SqlitePackageDetail {
    std::string id,json;
    unsigned status=200;
};
struct ReleaseQuery {
    std::uint32_t limit=25;
    std::optional<std::string> cursor;
};
struct DependencyQuery {
    std::uint32_t limit=25;
    std::string role;
    std::optional<std::string> cursor;
};
struct SourceQuery {
    std::uint32_t limit=25;
    std::optional<std::string> cursor;
};
class SqliteSnapshotReader {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit SqliteSnapshotReader(std::unique_ptr<Impl>);
public:
    SqliteSnapshotReader(SqliteSnapshotReader&&) noexcept;
    SqliteSnapshotReader& operator=(SqliteSnapshotReader&&) noexcept;
    ~SqliteSnapshotReader();
    SqliteSnapshotReader(const SqliteSnapshotReader&)=delete;
    SqliteSnapshotReader& operator=(const SqliteSnapshotReader&)=delete;
    static std::expected<SqliteSnapshotReader,ReadError> open(
        const std::filesystem::path& db,const std::string& channel,const std::string& snapshot={});
    // Returns metadata only, no payload fetch and no write path.
    std::expected<SqliteSnapshot,ReadError> read() const;
    std::expected<SqlitePackageDetail,ReadError> package_detail(const std::string& id) const;
    std::expected<SqlitePackageDetail,ReadError> snapshot_diff(const std::string& from,const SourceQuery&) const;
    std::expected<SqlitePackageDetail,ReadError> snapshots(const SourceQuery&) const;
    std::expected<SqlitePackageDetail,ReadError> sources(const SourceQuery&) const;
    std::expected<SqlitePackageDetail,ReadError> source_detail(const std::string& id) const;
    std::expected<SqlitePackageDetail,ReadError> dependents(const std::string& package,const DependencyQuery&) const;
    std::expected<SqlitePackageDetail,ReadError> dependencies(const std::string& id,const DependencyQuery&) const;
    std::expected<SqlitePackageDetail,ReadError> release_detail(const std::string& id) const;
    std::expected<SqlitePackageDetail,ReadError> releases(const std::string& package,const ReleaseQuery&) const;
    std::expected<SqlitePackagePage,ReadError> suggestions(const PackageQuery&) const;
    std::expected<SqlitePackagePage,ReadError> packages(const PackageQuery&) const;
};
}
