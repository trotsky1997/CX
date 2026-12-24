// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/analyzer/dependency_invalidation.hpp"

#include <cassert>
#include <stdexcept>
#include <vector>

namespace {
using namespace cx::analyzer;

const DependencyId doc{DependencyKind::document, "a.cpp"};
const DependencyId translation{DependencyKind::translation, "a.cpp"};
const DependencyId material{DependencyKind::material, "report"};
const DependencyId consumer{DependencyKind::material, "consumer"};
const DependencyId isolated{DependencyKind::document, "isolated.cpp"};

std::vector<DependencyNode> nodes() {
    return {{doc, 1}, {translation, 2}, {material, 3}, {consumer, 4}, {isolated, 5}};
}

std::vector<DependencyEdge> edges() {
    return {{translation, doc}, {material, translation}, {consumer, material}};
}

const AffectedDependency& find_affected(const InvalidationResult& result, const DependencyId& id) {
    for (const auto& entry : result.affected)
        if (entry.id == id) return entry;
    throw std::logic_error("missing affected dependency");
}

template<class F>
void expect_invalid(F operation) {
    bool caught = false;
    try { operation(); }
    catch (const std::invalid_argument&) { caught = true; }
    assert(caught);
}

void changed_versions_and_paths() {
    DependencyInvalidation graph(nodes(), edges());
    auto unchanged = graph.update_versions({{doc, 1}, {translation, 2}});
    assert(unchanged.seeds.empty() && unchanged.affected.empty() && !unchanged.truncated);
    auto result = graph.update_versions({{doc, 8}});
    assert(result.seeds == std::vector<DependencyId>{doc});
    assert(result.affected.size() == 4 && !result.truncated);
    assert((find_affected(result, consumer).reason_path == std::vector<DependencyId>{doc, translation, material, consumer}));
    assert(graph.versions().at(doc) == 8);
    assert(graph.versions().at(translation) == 2);
    auto reverse = graph.affected({consumer});
    assert(reverse.affected.size() == 1);
    assert(reverse.affected.front().id == consumer);
    auto again = graph.update_versions({{doc, 8}});
    assert(again.affected.empty());
    // Returned paths remain owned after later updates.
    assert(find_affected(result, consumer).reason_path.size() == 4);
}

void cycles_and_multiple_seeds() {
    auto declared = edges();
    declared.push_back({doc, consumer});
    declared.push_back({translation, doc});
    declared.push_back({material, material});
    DependencyInvalidation graph(nodes(), declared);
    auto result = graph.affected({doc, material, doc});
    assert(result.seeds.size() == 2);
    assert(result.affected.size() == 4 && !result.truncated);
    assert((find_affected(result, material).reason_path == std::vector<DependencyId>{material}));
    assert((find_affected(result, consumer).reason_path == std::vector<DependencyId>{material, consumer}));
    auto reordered = graph.affected({material, doc});
    for (const auto& entry : result.affected)
        assert(entry.reason_path == find_affected(reordered, entry.id).reason_path);
}

void bounded_closure() {
    DependencyInvalidation graph(nodes(), edges());
    auto depth = graph.affected({doc}, {10, 1});
    assert(depth.truncated && depth.affected.size() == 2);
    auto count = graph.affected({doc}, {2, 10});
    assert(count.truncated && count.affected.size() == 2);
    auto seed_only = graph.affected({doc}, {10, 0});
    assert(seed_only.truncated && seed_only.affected.size() == 1);
    auto leaf = graph.affected({consumer}, {1, 0});
    assert(!leaf.truncated && leaf.affected.size() == 1);
    auto empty = graph.affected({}, {0, 0});
    assert(!empty.truncated && empty.affected.empty());
    expect_invalid([&] { graph.affected({doc, translation}, {1, 10}); });
    auto committed = graph.update_versions({{doc, 9}}, {1, 0});
    assert(committed.truncated && graph.versions().at(doc) == 9);
}

void validation_is_atomic() {
    const DependencyId missing{DependencyKind::material, "missing"};
    expect_invalid([&] { DependencyInvalidation graph({{doc, 1}, {doc, 2}}, {}); });
    expect_invalid([&] { DependencyInvalidation graph(nodes(), {{doc, missing}}); });
    expect_invalid([&] { DependencyInvalidation graph({{{DependencyKind::document, ""}, 0}}, {}); });
    DependencyInvalidation graph(nodes(), edges());
    expect_invalid([&] { graph.affected({missing}); });
    expect_invalid([&] { graph.update_versions({{doc, 9}, {missing, 1}}); });
    assert(graph.versions().at(doc) == 1);
    expect_invalid([&] { graph.update_versions({{doc, 9}, {doc, 9}}); });
    assert(graph.versions().at(doc) == 1);
    expect_invalid([&] { graph.update_versions({{doc, 9}}, {0, 0}); });
    assert(graph.versions().at(doc) == 1);
}

void deterministic_diamond() {
    const DependencyId branch{DependencyKind::translation, "b.cpp"};
    auto declared_nodes = nodes();
    declared_nodes.push_back({branch, 1});
    auto declared_edges = edges();
    declared_edges.push_back({branch, doc});
    declared_edges.push_back({material, branch});
    DependencyInvalidation graph(declared_nodes, declared_edges);
    auto result = graph.affected({doc});
    assert((find_affected(result, material).reason_path == std::vector<DependencyId>{doc, translation, material}));
    assert(result.affected.size() == 5 && !result.truncated);
}
} // namespace

// Standalone source test entry point.
int main() {
    changed_versions_and_paths();
    cycles_and_multiple_seeds();
    bounded_closure();
    validation_is_atomic();
    deterministic_diamond();
}
