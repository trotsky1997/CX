#include <cx/core/bounded.hpp>
#include <array>

using Index = cx::Bounded<int, 0, 99>;
cx::core::Result<int> lookup(const std::array<int, 100>& table, int raw) {
    auto index = Index::make(raw);
    if (!index) return std::unexpected(index.error());
    return table[static_cast<std::size_t>(index->value())];
}
int main() {
    std::array<int, 100> table{};
    table[99] = 42;
    return lookup(table, 99) == 42 && !lookup(table, 100) ? 0 : 1;
}
