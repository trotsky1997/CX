// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cx/test/parameterized.hpp"
#include "cx/model.hpp"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::test {

// These limits bound registration work and the number and size of diagnostics.
inline constexpr std::size_t table_row_limit = 4096;
inline constexpr std::size_t table_name_limit = 256;

struct TableOptions {
    std::size_t max_rows = 1024;
};

enum class TableIssueKind {
    invalid_table, row_limit, invalid_name, duplicate_name, decode, registration, empty_body
};

struct TableIssue {
    TableIssueKind kind;
    std::optional<std::size_t> index;
    std::string name;
    std::string message;
};

struct TableRegistration {
    std::size_t registered = 0;
    std::vector<TableIssue> issues;
    bool ok() const noexcept { return issues.empty(); }
};

// A sequence of named rows can represent duplicate names, unlike a JSON object.
struct NamedTableRow {
    std::string name;
    cx::model::impl::value value;
};

namespace detail {
inline std::string table_label(std::string_view kind, std::string_view name) {
    return std::string(kind) + ":" + std::to_string(name.size()) + ":" + std::string(name);
}

inline bool table_valid_name(std::string_view name) {
    if (name.empty() || name.size() > table_name_limit) return false;
    while (!name.empty()) {
        const auto byte = static_cast<unsigned char>(name.front());
        if (byte < 0x20 || byte == 0x7f) return false;
        const auto n = cx::model::impl::json::utf8(name);
        if (!n) return false;
        name.remove_prefix(n);
    }
    return true;
}

inline bool table_size_ok(TableRegistration& result, std::size_t size, TableOptions options) {
    if (size <= (std::min)(options.max_rows, table_row_limit)) return true;
    result.issues.push_back({TableIssueKind::row_limit, {}, {}, "Table exceeds the row limit"});
    return false;
}

template<class T, class Decode>
void table_add_row(TableRegistration& result, Registry& target,
                   std::string_view suite, std::string_view base,
                   std::size_t index, std::string_view name, bool named,
                   const cx::model::impl::value& input, std::set<std::string>& seen,
                   const ParameterBody<T>& body, Decode& decode,
                   const SourceLocation& source, const std::vector<std::string>& tags) {
    if (named) {
        if (!table_valid_name(name)) {
            result.issues.push_back({TableIssueKind::invalid_name, index, {}, "Invalid row name"});
            return;
        }
        if (!seen.emplace(name).second) {
            result.issues.push_back({TableIssueKind::duplicate_name, index, std::string(name), "Duplicate row name"});
            return;
        }
    }
    auto decoded = decode(input);
    if (!decoded) {
        result.issues.push_back({TableIssueKind::decode, index, std::string(name), "Row failed typed decoding"});
        return;
    }
    auto label = table_label(named ? "name" : "index", name);
    const auto test_name = parameterized_name(base, label);
    auto value = std::make_shared<const T>(std::move(*decoded));
    TestFunction callback = [body, value = std::move(value)](Context& context) {
        body(context, *value);
    };
    if (target.add_function(suite, test_name, std::move(callback), source, tags)) {
        ++result.registered;
    } else {
        result.issues.push_back({TableIssueKind::registration, index, std::string(name), "Registry rejected row"});
    }
}
} // namespace detail

// Decode must accept a const JSON value and return an expected-like result
// containing T on success. The default decoder uses cx-model's typed validation.
// Callbacks own their decoded values and remain valid after the table is destroyed.
template<class T, class Decode>
TableRegistration add_table(Registry& target, std::string_view suite, std::string_view name,
                            const cx::model::impl::value& table, ParameterBody<T> body,
                            Decode decode, TableOptions options = {},
                            SourceLocation source = SourceLocation::current(),
                            std::vector<std::string> tags = {}) {
    using namespace cx::model::impl;
    TableRegistration result;
    if (!body) {
        result.issues.push_back({TableIssueKind::empty_body, {}, {}, "Missing table callback"});
        return result;
    }
    if (!table.is<array>() && !table.is<object>()) {
        result.issues.push_back({TableIssueKind::invalid_table, {}, {}, "Expected an array or object table"});
        return result;
    }
    std::set<std::string> seen;
    if (table.is<array>()) {
        const auto& rows = table.as<array>();
        if (!detail::table_size_ok(result, rows.size(), options)) return result;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            auto label = std::to_string(i);
            detail::table_add_row<T>(result, target, suite, name, i, label, false, rows[i], seen,
                                     body, decode, source, tags);
        }
    } else {
        const auto& rows = table.as<object>();
        if (!detail::table_size_ok(result, rows.size(), options)) return result;
        std::size_t i = 0;
        for (const auto& [label, row] : rows) {
            detail::table_add_row<T>(result, target, suite, name, i++, label, true, row, seen,
                                     body, decode, source, tags);
        }
    }
    return result;
}

template<class T>
TableRegistration add_table(Registry& target, std::string_view suite, std::string_view name,
                            const cx::model::impl::value& table, ParameterBody<T> body,
                            TableOptions options = {}, SourceLocation source = SourceLocation::current(),
                            std::vector<std::string> tags = {}) {
    auto decode = [](const cx::model::impl::value& row) {
        return cx::model::impl::validate<T>(row);
    };
    return add_table<T>(target, suite, name, table, std::move(body), decode, options,
                        std::move(source), std::move(tags));
}

// Named sequences preserve input order and report repeated names individually.
template<class T, class Decode>
TableRegistration add_table(Registry& target, std::string_view suite, std::string_view name,
                            std::span<const NamedTableRow> rows, ParameterBody<T> body,
                            Decode decode, TableOptions options = {},
                            SourceLocation source = SourceLocation::current(),
                            std::vector<std::string> tags = {}) {
    TableRegistration result;
    if (!body) {
        result.issues.push_back({TableIssueKind::empty_body, {}, {}, "Missing table callback"});
        return result;
    }
    if (!detail::table_size_ok(result, rows.size(), options)) return result;
    std::set<std::string> seen;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        detail::table_add_row<T>(result, target, suite, name, i, rows[i].name, true, rows[i].value,
                                 seen, body, decode, source, tags);
    }
    return result;
}

template<class T>
TableRegistration add_table(Registry& target, std::string_view suite, std::string_view name,
                            std::span<const NamedTableRow> rows, ParameterBody<T> body,
                            TableOptions options = {}, SourceLocation source = SourceLocation::current(),
                            std::vector<std::string> tags = {}) {
    auto decode = [](const cx::model::impl::value& row) {
        return cx::model::impl::validate<T>(row);
    };
    return add_table<T>(target, suite, name, rows, std::move(body), decode, options,
                        std::move(source), std::move(tags));
}

} // namespace cx::test
