#include "../support/cx/gpui/reactive_table_model.hpp"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {
using namespace cx::gpui;

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::abort();
    }
}

struct Item {
    std::uint64_t id;
    std::string name;
};
using Items = std::vector<Item>;

std::vector<DataTableRow> project(const Items& items) {
    std::vector<DataTableRow> rows;
    for (const auto& item : items) rows.push_back({item.id, {item.name}});
    return rows;
}

std::vector<DataTableColumn> columns() { return {{"Name", 120, 40, 240}}; }

void test_model_changes_and_selection() {
    State<Items> source({{11, "Zulu"}, {22, "Alpha"}});
    ReactiveTableModel<Items> adapter(source, columns(), project);
    auto table = adapter.table_state();
    require(table->model().rows().size() == 2, "initial rows");
    require(table->select(11), "select stable ID");
    require(table->sort(0), "sort column");
    const auto revision = table->revision();
    source.set({{33, "Beta"}, {11, "Gamma"}, {22, "Alpha"}});
    require(table->revision() != revision, "source change notifies table");
    require(table->model().rows().size() == 3, "rows rebuilt");
    require(table->model().rows()[0].id == 22, "sort retained");
    require(table->model().selected_id() == 11, "selection retained by ID");
    require(table->model().selected_index() == 2, "selection follows sorted row");
    require(table->model().rows()[2].cells[0] == "Gamma", "updated cells");
    source.set({{22, "Alpha"}});
    require(!table->model().selected_id(), "removed selection cleared");
    require(!table->select(11), "removed ID cannot be selected");
}

void test_edit_and_binding() {
    State<Items> source({{7, "Before"}});
    int edits = 0;
    ReactiveTableModel<Items> adapter(source, columns(), project,
        [&](std::uint64_t id, std::size_t column, std::string_view value)
            -> ReactiveTableRows::EditResult {
            ++edits;
            if (value.empty()) return std::unexpected("name is required");
            require(id == 7 && column == 0, "edit target");
            source.update([&](Items& items) {
                for (auto& item : items) if (item.id == id) item.name = value;
            });
            return {};
        });
    auto table = adapter.table_state();
    require(!adapter.commit_edit(9, 0, "X"), "unknown ID rejected");
    require(!adapter.commit_edit(7, 1, "X"), "unknown column rejected");
    require(edits == 0, "invalid targets do not invoke callback");
    require(!adapter.commit_edit(7, 0, ""), "validation error returned");
    require(table->model().rows()[0].cells[0] == "Before", "rejected edit unchanged");
    require(adapter.commit_edit(7, 0, "After").has_value(), "accepted edit");
    require(source.get()[0].name == "After", "owner updated");
    require(table->model().rows()[0].cells[0] == "After", "edit reflected by subscription");
    ModelBinding<Items> binding(source,
        [](std::string_view text) -> std::expected<Items, std::string> {
            return Items{{7, std::string(text)}};
        },
        [](const Items& items) -> std::expected<std::string, std::string> {
            return items.empty() ? std::string{} : items[0].name;
        });
    require(binding.load("Loaded").has_value(), "binding load");
    require(table->model().rows()[0].cells[0] == "Loaded", "binding changes reflected");
}

void test_unsubscribe_release() {
    State<Items> source({{1, "Initial"}});
    std::shared_ptr<DataTableState> table;
    int projections = 0;
    std::weak_ptr<int> lifetime;
    {
        auto token = std::make_shared<int>(1);
        lifetime = token;
        ReactiveTableModel<Items> adapter(source, columns(),
            [&, token](const Items& items) {
                ++projections;
                return project(items);
            });
        token.reset();
        table = adapter.table_state();
        source.set({{1, "Live"}});
        require(projections == 2, "subscribed projection");
        adapter.disconnect();
        require(!adapter.connected(), "disconnected");
        require(!adapter.commit_edit(1, 0, "X"), "disconnected edit rejected");
        require(lifetime.expired(), "subscription releases projection");
        source.set({{1, "Later"}});
        require(projections == 2, "no projection after disconnect");
        require(table->model().rows()[0].cells[0] == "Live", "snapshot retained");
    }
    {
        ReactiveTableModel<Items> adapter(source, columns(),
            [&](const Items& items) { ++projections; return project(items); });
        table = adapter.table_state();
    }
    const auto count = projections;
    source.set({});
    require(projections == count, "destruction unsubscribes");
    require(table->model().rows().size() == 1, "element state survives adapter");
}

void test_duplicate_ids() {
    State<Items> source({{1, "Original"}});
    ReactiveTableModel<Items> adapter(source, columns(), project);
    auto table = adapter.table_state();
    require(table->select(1), "select original");
    bool rejected = false;
    try { source.set({{2, "A"}, {2, "B"}}); }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "duplicate IDs rejected");
    require(table->model().rows().size() == 1 && table->model().selected_id() == 1,
            "invalid projection preserves table");
    source.set({{1, "Recovered"}});
    require(table->model().rows()[0].cells[0] == "Recovered", "valid update recovers");
}
} // namespace

int main() {
    test_model_changes_and_selection();
    test_edit_and_binding();
    test_unsubscribe_release();
    test_duplicate_ids();
}
