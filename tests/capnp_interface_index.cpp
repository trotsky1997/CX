#include <cx/model/capnp_interface.hpp>
#include <cx/model/capnp_interface_index.hpp>

#include <cstdlib>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace {
namespace model = cx::model::capnp::interface_model;
namespace idx = cx::model::capnp::interface_index;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

model::Method method(std::string name, std::uint16_t ordinal) {
    model::Method result;
    result.name = std::move(name);
    result.ordinal = ordinal;
    return result;
}

model::Interface interface(std::string name, std::vector<std::string> bases,
                           std::vector<model::Method> methods) {
    model::Interface result;
    result.name = std::move(name);
    result.extends = std::move(bases);
    result.methods = std::move(methods);
    return result;
}

void parsed_interface() {
    auto document = model::parse(R"capnp(
@0x9a8b7c6d5e4f3210;
interface Calculator {
  add @0 (a :Int32, b :Int32) -> (value :Int32);
  label @1 () -> (value :Text);
}
)capnp");
    check(document.has_value(), "parse Calculator");
    std::vector<model::Interface> declarations{document->declaration};
    auto index = idx::build("Calculator", declarations);
    check(index.has_value(), "build parsed interface");
    check(index->root_name() == "Calculator", "root name");
    check(index->methods().size() == 2, "parsed method count");
    auto add = index->find_name("add");
    check(add.has_value(), "find parsed method");
    check((*add)->method.ordinal == 0, "parsed ordinal");
    check((*add)->method.parameters.size() == 2, "parsed parameters");
    check((*add)->method.results.size() == 1, "parsed results");
    check((*add)->method.parameters[0].type.name == "Int32", "parsed parameter type");
    check(index->find_ordinal(1).has_value(), "find parsed ordinal");
    declarations.clear();
    document = std::unexpected(model::Error{});
    auto label = index->find_name("label");
    check(label.has_value() && (*label)->method.results[0].type.name == "Text",
          "index owns parsed data");
}

void inheritance() {
    std::vector<model::Interface> declarations{
        interface("Root", {"Left", "Right"}, {method("rootLater", 2), method("rootFirst", 0)}),
        interface("Left", {"Base"}, {method("shared", 0)}),
        interface("Right", {"Base"}, {method("shared", 0)}),
        interface("Base", {}, {method("base", 0)})
    };
    auto index = idx::build("Root", declarations);
    check(index.has_value(), "build diamond");
    const auto entries = index->methods();
    check(entries.size() == 5, "diamond base visited once");
    check(entries[0].declaring_interface == "Base", "base first");
    check(entries[1].declaring_interface == "Left", "left before right");
    check(entries[2].declaring_interface == "Right", "right before root");
    check(entries[3].method.name == "rootFirst" && entries[4].method.name == "rootLater",
          "local ordinal order");
    check(!index->find_name("shared"), "ambiguous inherited name");
    check(!index->find_ordinal(0), "ambiguous ordinal");
    auto left = index->find_name("Left", "shared");
    check(left.has_value() && (*left)->declaring_interface == "Left", "qualified name");
    auto right = index->find_ordinal("Right", 0);
    check(right.has_value() && (*right)->declaring_interface == "Right", "qualified ordinal");
    check(index->find_name("base").has_value(), "unique inherited name");
    check(index->find_ordinal(2).has_value(), "unique ordinal");
    check(!index->find_name("Root", "base"), "qualified lookup requires declaring owner");
    check(!index->find_ordinal("Missing", 0), "missing owner");
    check(!index->find_name("missing"), "missing name");
    check(!index->find_ordinal(99), "missing ordinal");
}

void diagnostics() {
    std::vector<model::Interface> declarations{
        interface("A", {"B"}, {}), interface("B", {"A"}, {})
    };
    auto cycle = idx::build("A", declarations);
    check(!cycle && cycle.error().message.find("A -> B -> A") != std::string::npos,
          "cycle path diagnostic");
    declarations[0].extends = {"A"};
    cycle = idx::build("A", declarations);
    check(!cycle && cycle.error().message.find("A -> A") != std::string::npos,
          "self cycle");
    declarations[0].extends = {"Missing"};
    declarations[0].location = {17, 3, 4};
    auto missing = idx::build("A", declarations);
    check(!missing && missing.error().location.offset == 17 &&
          missing.error().message.find("Missing") != std::string::npos, "missing base");
    check(!idx::build("Unknown", declarations), "missing root");
    declarations[0].extends.clear();
    declarations[0].methods = {method("same", 0), method("same", 1)};
    declarations[0].methods[1].location = {25, 5, 2};
    auto duplicate = idx::build("A", declarations);
    check(!duplicate && duplicate.error().location.offset == 25 &&
          duplicate.error().message.find("duplicate method name") != std::string::npos,
          "duplicate method name");
    declarations[0].methods = {method("first", 7), method("second", 7)};
    duplicate = idx::build("A", declarations);
    check(!duplicate && duplicate.error().message.find("duplicate method ordinal") != std::string::npos,
          "duplicate ordinal");
    declarations[0].methods.clear();
    declarations.push_back(interface("A", {}, {}));
    duplicate = idx::build("A", declarations);
    check(!duplicate && duplicate.error().message.find("duplicate interface") != std::string::npos,
          "duplicate interface");
}

void deep_chain() {
    std::vector<model::Interface> declarations;
    constexpr std::size_t count = 4096;
    for (std::size_t i = 0; i < count; ++i) {
        auto name = "I" + std::to_string(i);
        std::vector<std::string> bases;
        if (i != 0) bases.push_back("I" + std::to_string(i - 1));
        declarations.push_back(interface(std::move(name), std::move(bases), {}));
    }
    declarations.front().methods.push_back(method("first", 0));
    auto index = idx::build(declarations.back().name, declarations);
    check(index.has_value() && index->methods().size() == 1, "deep inheritance chain");
}

} // namespace

int main() {
    parsed_interface();
    inheritance();
    diagnostics();
    deep_chain();
    return EXIT_SUCCESS;
}
