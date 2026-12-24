#include "cx/gpui/entities.hpp"

#include <cassert>
#include <vector>

using namespace cx::gpui;

int main() {
    EntityTree tree(5);
    const auto root = tree.create();
    assert(root);
    assert(!tree.create());
    const auto first = tree.create(*root);
    const auto second = tree.create(*root);
    const auto grandchild = tree.create(*first);
    assert(first && second && grandchild);
    assert(tree.set_bounds(*root, {0, 0, 100, 100}));
    assert(tree.set_bounds(*first, {0, 0, 80, 80}));
    assert(tree.set_bounds(*second, {0, 0, 80, 80}));
    assert(tree.set_bounds(*grandchild, {10, 10, 20, 20}));

    assert((tree.children(*root) == std::vector<EntityId>{*first, *second}));
    assert(tree.hit_test({15, 15}) == grandchild);
    assert(tree.set_visible(*first, false));
    assert(tree.hit_test({15, 15}) == second);
    assert(tree.set_visible(*first, true));
    assert(tree.set_enabled(*second, false));
    assert(tree.hit_test({15, 15}) == grandchild);

    assert(!tree.reparent(*root, *first));
    assert(!tree.reparent(*first, *grandchild));
    assert((tree.children(*root) == std::vector<EntityId>{*first, *second}));
    assert(tree.find(*grandchild)->parent == *first);
    assert(tree.reparent(*first, *second));
    assert((tree.children(*root) == std::vector<EntityId>{*second}));
    assert((tree.children(*second) == std::vector<EntityId>{*first}));
    assert(tree.find(*first)->parent == *second);

    assert(tree.remove(*second));
    assert(tree.size() == 1);
    assert(tree.find(*first) == nullptr);
    assert(tree.find(*grandchild) == nullptr);
    assert(tree.find(*root) != nullptr);
    const auto replacement = tree.create(*root);
    assert(replacement);
    assert(tree.size() == 2);
    assert(!tree.create(*replacement) || tree.size() <= tree.maximum_count());

    EntityTree bounded(1);
    assert(bounded.create());
    assert(!bounded.create());
    assert(bounded.size() == 1);
}
