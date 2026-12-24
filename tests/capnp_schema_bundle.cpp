// SPDX-License-Identifier: Apache-2.0
#include "cx/model/capnp_schema_bundle.hpp"

#include <cassert>
#include <string>
#include <utility>
#include <vector>

using namespace cx::model::capnp::schema;

namespace {

const char* root_source = R"capnp(
@0x9e9b0e6a31d7c201;
using First = import "../types/first.capnp";
using Second = import "../types/second.capnp";
struct Root {
  first @0 :First.First;
  second @1 :Second.Second;
}
)capnp";

const char* first_source = R"capnp(
@0x9e9b0e6a31d7c202;
struct First {
  value @0 :Text;
}
)capnp";

const char* second_source = R"capnp(
@0x9e9b0e6a31d7c203;
using Shared = import "./first.capnp";
struct Second {
  value @0 :Shared.First;
}
)capnp";

CapnpSchemaBundle make_bundle() {
    auto bundle = CapnpSchemaBundle::create("/schemas", {
        {"app/./root.capnp", root_source},
        {"types/first.capnp", first_source},
        {"types/second.capnp", second_source}
    });
    assert(bundle);
    return std::move(*bundle);
}

void test_graph() {
    auto bundle = make_bundle();
    auto graph = bundle.parse_graph("app/root.capnp");
    assert(graph);
    assert(graph->root_identity == "/schemas/app/root.capnp");
    assert(graph->nodes.size() == 3);
    const auto* root = graph->find(graph->root_identity);
    assert(root && root->imports.size() == 2);
    const auto* first = graph->resolve_alias(root->identity, "First");
    const auto* second = graph->resolve_alias(root->identity, "Second");
    assert(first && second);
    assert(first->identity == "/schemas/types/first.capnp");
    assert(second->identity == "/schemas/types/second.capnp");
    assert(first->source == first_source);
    assert(graph->resolve_alias(second->identity, "Shared") == first);
    assert(!graph->resolve_alias(first->identity, "Shared"));
}

void test_native_loader_ownership() {
    auto load = [] {
        auto bundle = make_bundle();
        return bundle.loader();
    }();
    auto source = load("../types/./first.capnp", "/schemas/app/root.capnp");
    assert(source);
    assert(source->identity == "/schemas/types/first.capnp");
    assert(source->text == first_source);
    auto graph = parse_import_graph("/schemas/app/root.capnp", root_source, load);
    assert(graph && graph->nodes.size() == 3);
    auto missing = load("missing.capnp", "/schemas/app/root.capnp");
    assert(!missing && !missing.error().message.empty());
}

void test_paths_and_missing() {
    auto bundle = make_bundle();
    auto name = bundle.identity("app/../types/first.capnp");
    assert(name && *name == \/schemas/types/first.capnp");
    auto escape = bundle.resolve("../../outside.capnp", "/schemas/app/root.capnp");
    assert(!escape && escape.error().kind == BundleErrorKind::invalid_path);
    auto absolute = bundle.resolve("/schemas/types/first.capnp", "/schemas/app/root.capnp");
    assert(!absolute && absolute.error().kind == BundleErrorKind::invalid_path);
    auto missing = bundle.resolve("missing.capnp", "/schemas/app/root.capnp");
    assert(!missing && missing.error().kind == BundleErrorKind::missing_source);
    assert(missing.error().identity == "/schemas/app/missing.capnp");
    auto absent_root = bundle.parse_graph("absent.capnp");
    assert(!absent_root && absent_root.error().kind == BundleErrorKind::missing_source);
    auto duplicate = CapnpSchemaBundle::create("/schemas", {
        {"types/first.capnp", first_source},
        {"types/../types/first.capnp", first_source}
    });
    assert(!duplicate && duplicate.error().kind == BundleErrorKind::duplicate_identity);
    auto outside = CapnpSchemaBundle::create("/schemas", {{"/schemas-other/a", ""}});
    assert(!outside && outside.error().kind == BundleErrorKind::invalid_path);
}

void test_missing_import() {
    auto bundle = CapnpSchemaBundle::create("/schemas", {{"root.capnp", R"capnp(@0x9e9b0e6a31d7c204;
using Missing = import "missing.capnp";
)capnp"}});
    assert(bundle);
    auto graph = bundle->parse_graph("root.capnp");
    assert(!graph);
    assert(graph.error().kind == BundleErrorKind::missing_source);
    assert(graph.error().identity == "/schemas/missing.capnp");
    assert(graph.error().location.line == 2);
}

void test_cycle() {
    auto bundle = CapnpSchemaBundle::create("/schemas", {
        {"a.capnp", R"capnp(@0x9e9b0e6a31d7c205;
using B = import "b.capnp";
)capnp"},
        {"b.capnp", R"capnp(@0x9e9b0e6a31d7c206;
using A = import "./a.capnp";
)capnp"}
    });
    assert(bundle);
    auto graph = bundle->parse_graph("a.capnp");
    assert(!graph);
    assert(graph.error().kind == BundleErrorKind::cycle);
    assert(graph.error().identity == "/schemas/a.capnp");
    assert(graph.error().location.line == 2);
}

void test_limits() {
    auto bundle = make_bundle();
    ImportGraphLimits limits;
    limits.max_files = 2;
    auto files = bundle.parse_graph("app/root.capnp", limits);
    assert(!files && files.error().kind == BundleErrorKind::limit_exceeded);
    limits = {};
    limits.max_depth = 0;
    auto depth = bundle.parse_graph("app/root.capnp", limits);
    assert(!depth && depth.error().kind == BundleErrorKind::limit_exceeded);
    limits = {};
    limits.max_bytes = 1;
    auto bytes = bundle.parse_graph("app/root.capnp", limits);
    assert(!bytes && bytes.error().kind == BundleErrorKind::limit_exceeded);
}

} // namespace

int main() {
    test_graph();
    test_native_loader_ownership();
    test_paths_and_missing();
    test_missing_import();
    test_cycle();
    test_limits();
}
