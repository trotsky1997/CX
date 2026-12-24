// SPDX-License-Identifier: Apache-2.0
#include "../src/ninja_dyndep.hpp"
#include <cassert>

using namespace cx::migration::ninja;

namespace {

template <class F> void expect_error(F f) {
    bool failed = false;
    try { f(); } catch (...) { failed = true; }
    assert(failed);
}

std::shared_ptr<Edge> module_edge(const string &output) {
    auto edge = std::make_shared<Edge>();
    edge->at = {"build.ninja", 4, 1};
    edge->rule = std::make_shared<Rule>();
    edge->outputs = {output};
    return edge;
}

void module_dependencies() {
    const string text =
        "ninja_dyndep_version = 1\r\n"
        "build obj/math.o | bmi/math.pcm: dyndep\r\n"
        "  restat = 1\r\n"
        "build obj/use.o: dyndep | $\r\n"
        "  bmi/math.pcm bmi/part$ name.pcm drive$:part$$.pcm\r\n";
    auto parsed = parse_dyndep(text, "modules.dd");
    assert(parsed.version_at.line == 1);
    assert(parsed.records.size() == 2);
    const auto &producer = parsed.records[0];
    assert(producer.output.name == "obj/math.o");
    assert(producer.implicit_outputs.size() == 1);
    assert(producer.implicit_outputs[0].name == "bmi/math.pcm");
    assert(producer.restat && producer.restat_at->line == 3);
    const auto &consumer = parsed.records[1];
    assert(consumer.implicit_inputs.size() == 3);
    assert(consumer.implicit_inputs[1].name == "bmi/part name.pcm");
    assert(consumer.implicit_inputs[2].name == "drive:part$.pcm");
    assert(consumer.implicit_inputs[0].at.line == 5);
    assert(consumer.implicit_inputs[0].at.column == 3);
    assert(!consumer.restat);

    File graph;
    auto math = module_edge("obj/math.o");
    auto use = module_edge("obj/use.o");
    graph.by_output.emplace(math->outputs.front(), math);
    graph.by_output.emplace(use->outputs.front(), use);
    auto bound = bind_dyndep(parsed, graph, {use, math});
    assert(bound.size() == 2);
    assert(bound[0].edge.get() == math.get());
    assert(bound[1].edge.get() == use.get());
    assert(graph.by_output.size() == 2);
    expect_error([&] { bind_dyndep(parsed, graph, {math}); });
    expect_error([&] { bind_dyndep(parsed, graph, {math, use, use}); });
    auto incomplete = parse_dyndep("ninja_dyndep_version = 1\nbuild obj/math.o: dyndep\n", "x.dd");
    expect_error([&] { bind_dyndep(incomplete, graph, {math, use}); });
    graph.by_output.emplace("bmi/math.pcm", use);
    expect_error([&] { bind_dyndep(parsed, graph, {math, use}); });
}

void syntax_cases() {
    auto empty = parse_dyndep("# module scan\nninja_dyndep_version = 1.0\n", "empty.dd");
    assert(empty.records.empty());
    auto escaped = parse_dyndep("ninja_dyndep_version=1\nbuild a$ b.o: dyndep | x$$y x$:z\n", "esc.dd");
    assert(escaped.records[0].output.name == "a b.o");
    assert(escaped.records[0].implicit_inputs[0].name == "x$y");
    assert(escaped.records[0].implicit_inputs[1].name == "x:z");
    for (const string text : {
             "", "build a: dyndep\n", "ninja_dyndep_version = 2\n",
             "ninja_dyndep_version = 1\nbuild a b: dyndep\n",
             "ninja_dyndep_version = 1\nbuild a: other\n",
             "ninja_dyndep_version = 1\nbuild a: dyndep x\n",
             "ninja_dyndep_version = 1\nbuild a: dyndep || x\n",
             "ninja_dyndep_version = 1\nbuild a: dyndep |\n",
             "ninja_dyndep_version = 1\nbuild a: dyndep | $var\n",
             "ninja_dyndep_version = 1\nbuild a: dyndep\n  restat = 1\n  restat = 1\n",
             "ninja_dyndep_version = 1\nbuild a: dyndep\nbuild a: dyndep\n",
             "ninja_dyndep_version = 1\nbuild a | a: dyndep\n"})
        expect_error([&] { parse_dyndep(text, "bad.dd"); });
}

} // namespace

int main() {
    module_dependencies();
    syntax_cases();
}
