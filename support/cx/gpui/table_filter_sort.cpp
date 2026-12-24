#include "table_filter_sort.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <utility>

namespace cx::gpui {
namespace {

bool unique_ids(const std::vector<DataTableRow>& rows) {
    std::unordered_set<std::uint64_t> ids;
    for (const auto& row : rows)
        if (!ids.insert(row.id).second) return false;
    return true;
}

bool contains_id(const std::vector<DataTableRow>& rows, std::uint64_t id) noexcept {
    return std::any_of(rows.begin(), rows.end(), [id](const auto& row) { return row.id == id; });
}

char fold_ascii(char c) noexcept {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
}

std::string folded(std::string_view text, bool sensitive) {
    std::string result(text);
    if (!sensitive) std::transform(result.begin(), result.end(), result.begin(), fold_ascii);
    return result;
}

std::string_view cell_at(const DataTableRow& row, std::size_t column) noexcept {
    return column < row.cells.size() ? std::string_view(row.cells[column]) : std::string_view{};
}

bool matches(std::string_view cell, const TableProjectionFilter& filter) {
    const auto value = folded(cell, filter.case_sensitive);
    const auto query = folded(filter.text, filter.case_sensitive);
    switch (filter.match) {
    case TableTextMatch::contains: return value.find(query) != std::string::npos;
    case TableTextMatch::equals: return value == query;
    case TableTextMatch::starts_with: return value.starts_with(query);
    }
    return false;
}

bool accepts(const DataTableRow& row, const TableProjectionFilter& filter,
             std::size_t columns) {
    if (filter.text.empty()) return true;
    if (filter.column) return matches(cell_at(row, *filter.column), filter);
    for (std::size_t i = 0; i < columns; ++i)
        if (matches(cell_at(row, i), filter)) return true;
    return false;
}

template<class T>
std::optional<T> number(std::string_view text) {
    if (text.empty()) return std::nullopt;
    T value{};
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end) return std::nullopt;
    if constexpr (std::is_floating_point_v<T>) {
        if (!std::isfinite(value)) return std::nullopt;
    }
    return value;
}

template<class T>
bool numeric_less(std::string_view a, std::string_view b, bool ascending) {
    const auto left = number<T>(a);
    const auto right = number<T>(b);
    if (!left) return false;
    if (!right) return true;
    return ascending ? *left < *right : *right < *left;
}

bool row_less(const DataTableRow& a, const DataTableRow& b, const TableProjectionSort& sort) {
    const auto left = cell_at(a, sort.column);
    const auto right = cell_at(b, sort.column);
    switch (sort.comparison) {
    case TableComparison::integer: return numeric_less<std::int64_t>(left, right, sort.ascending);
    case TableComparison::real: return numeric_less<double>(left, right, sort.ascending);
    case TableComparison::text: {
        const auto l = folded(left, sort.case_sensitive);
        const auto r = folded(right, sort.case_sensitive);
        return sort.ascending ? l < r : r < l;
    }
    }
    return false;
}

} // namespace

TableFilterSortModel::TableFilterSortModel(std::vector<DataTableColumn> columns,
    std::vector<DataTableRow> rows, std::uint64_t version, float row_height,
    float viewport_height, std::size_t overscan)
    : source_(std::move(rows)), version_(version), column_count_(columns.size()) {
    if (!unique_ids(source_)) throw std::invalid_argument("table row IDs must be unique");
    for (auto& row : source_) row.cells.resize(column_count_);
    table_ = std::make_shared<DataTableState>(std::move(columns), source_, row_height,
                                              viewport_height, overscan);
}

std::shared_ptr<DataTableState> TableFilterSortModel::table_state() const noexcept { return table_; }
std::uint64_t TableFilterSortModel::version() const noexcept { return version_; }
const std::vector<DataTableRow>& TableFilterSortModel::source_rows() const noexcept { return source_; }
std::optional<TableProjectionSort> TableFilterSortModel::sort() const { return sort_; }
std::optional<TableProjectionFilter> TableFilterSortModel::filter() const { return filter_; }

std::vector<DataTableRow> TableFilterSortModel::project(const std::vector<DataTableRow>& rows,
    const std::optional<TableProjectionSort>& sort,
    const std::optional<TableProjectionFilter>& filter) const {
    std::vector<DataTableRow> result;
    result.reserve(rows.size());
    for (const auto& row : rows)
        if (!filter || accepts(row, *filter, column_count_)) result.push_back(row);
    if (sort) std::stable_sort(result.begin(), result.end(), [&](const auto& a, const auto& b) {
        return row_less(a, b, *sort);
    });
    return result;
}

std::optional<std::size_t> TableFilterSortModel::view_index(std::uint64_t id) const noexcept {
    const auto& rows = table_->model().rows();
    for (std::size_t i = 0; i < rows.size(); ++i)
        if (rows[i].id == id) return i;
    return std::nullopt;
}

std::optional<std::uint64_t> TableFilterSortModel::selected_id() const noexcept {
    if (const auto id = table_->model().selected_id()) return id;
    // A hidden selection has no corresponding table selection.
    if (selection_ && !view_index(*selection_)) return selection_;
    return std::nullopt;
}

void TableFilterSortModel::publish(std::vector<DataTableRow> rows,
                                   std::optional<std::uint64_t> selection) {
    selection_ = selection;
    // Clear before replacement so a hidden ID cannot retain a stale selection.
    (void)table_->select(std::nullopt);
    if (!table_->set_rows(std::move(rows))) throw std::logic_error("duplicate projected IDs");
    if (selection_ && view_index(*selection_)) (void)table_->select(selection_);
}

bool TableFilterSortModel::replace_rows(std::vector<DataTableRow> rows, std::uint64_t version) {
    if (version <= version_ || !unique_ids(rows)) return false;
    for (auto& row : rows) row.cells.resize(column_count_);
    auto projected = project(rows, sort_, filter_);
    auto selection = selected_id();
    if (selection && !contains_id(rows, *selection)) selection.reset();
    source_ = std::move(rows);
    version_ = version;
    publish(std::move(projected), selection);
    return true;
}

bool TableFilterSortModel::set_sort(std::optional<TableProjectionSort> sort) {
    if (sort && (sort->column >= column_count_ ||
        (sort->comparison != TableComparison::text && sort->comparison != TableComparison::integer &&
         sort->comparison != TableComparison::real))) return false;
    auto projected = project(source_, sort, filter_);
    const auto selection = selected_id();
    sort_ = sort;
    publish(std::move(projected), selection);
    return true;
}

bool TableFilterSortModel::set_filter(std::optional<TableProjectionFilter> filter) {
    if (filter && ((filter->column && *filter->column >= column_count_) ||
        (filter->match != TableTextMatch::contains && filter->match != TableTextMatch::equals &&
         filter->match != TableTextMatch::starts_with))) return false;
    auto projected = project(source_, sort_, filter);
    const auto selection = selected_id();
    filter_ = std::move(filter);
    publish(std::move(projected), selection);
    return true;
}

bool TableFilterSortModel::select(std::optional<std::uint64_t> id) {
    if (id && !contains_id(source_, *id)) return false;
    selection_ = id;
    return table_->select(id && view_index(*id) ? id : std::nullopt);
}

} // namespace cx::gpui
