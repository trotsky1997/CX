#include <cx/model/capnp_interface_index.hpp>

#include <algorithm>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace cx::model::capnp::interface_index {
namespace {

Error error(InterfaceModel::Location location, std::string message) {
    return Error{location, std::move(message)};
}

std::expected<const Entry*, Error> find_entry(
    std::span<const Entry> entries, std::string_view owner, bool qualified,
    std::string_view name, std::uint16_t ordinal, bool by_name) {
    const Entry* found = nullptr;
    for (const auto& entry : entries) {
        if (qualified && entry.declaring_interface != owner) continue;
        if (by_name ? entry.method.name != name : entry.method.ordinal != ordinal) continue;
        if (found) {
            return std::unexpected(error(entry.method.location,
                by_name ? "ambiguous method name: " + std::string(name)
                        : "ambiguous method ordinal: " + std::to_string(ordinal)));
        }
        found = &entry;
    }
    if (found) return found;
    std::string key = by_name ? std::string(name) : "@" + std::to_string(ordinal);
    if (qualified) key = std::string(owner) + "." + key;
    return std::unexpected(error({}, "method not found: " + key));
}

} // namespace

std::span<const Entry> Index::methods() const noexcept {
    return entries_;
}

std::string_view Index::root_name() const noexcept {
    return root_;
}

std::expected<const Entry*, Error> Index::find_name(std::string_view name) const {
    return find_entry(entries_, {}, false, name, 0, true);
}

std::expected<const Entry*, Error> Index::find_ordinal(std::uint16_t ordinal) const {
    return find_entry(entries_, {}, false, {}, ordinal, false);
}

std::expected<const Entry*, Error> Index::find_name(
    std::string_view owner, std::string_view name) const {
    return find_entry(entries_, owner, true, name, 0, true);
}

std::expected<const Entry*, Error> Index::find_ordinal(
    std::string_view owner, std::uint16_t ordinal) const {
    return find_entry(entries_, owner, true, {}, ordinal, false);
}

std::expected<Index, Error> build(
    std::string_view root, std::span<const InterfaceModel::Interface> interfaces) {
    using Interface = InterfaceModel::Interface;
    std::unordered_map<std::string_view, const Interface*> declarations;
    for (const auto& declaration : interfaces) {
        if (declaration.name.empty()) {
            return std::unexpected(error(declaration.location, "empty interface name"));
        }
        if (!declarations.emplace(declaration.name, &declaration).second) {
            return std::unexpected(error(declaration.location,
                "duplicate interface: " + declaration.name));
        }
    }
    const auto root_it = declarations.find(root);
    if (root_it == declarations.end()) {
        return std::unexpected(error({}, "interface not found: " + std::string(root)));
    }

    Index index;
    index.root_ = root;

    // An explicit DFS stack avoids recursion limits on long inheritance chains.
    enum class State { visiting, complete };
    std::unordered_map<const Interface*, State> states;
    struct Frame {
        const Interface* declaration;
        std::size_t next_base;
    };
    std::vector<Frame> stack;
    auto enter = [&](const Interface* declaration) -> std::expected<void, Error> {
        std::unordered_set<std::string_view> names;
        std::unordered_set<std::uint16_t> ordinals;
        for (const auto& method : declaration->methods) {
            if (method.name.empty()) {
                return std::unexpected(error(method.location,
                    "empty method name in " + declaration->name));
            }
            if (!names.insert(method.name).second) {
                return std::unexpected(error(method.location,
                    "duplicate method name in " + declaration->name + ": " + method.name));
            }
            if (!ordinals.insert(method.ordinal).second) {
                return std::unexpected(error(method.location,
                    "duplicate method ordinal in " + declaration->name + ": " +
                    std::to_string(method.ordinal)));
            }
        }
        states.emplace(declaration, State::visiting);
        stack.push_back({declaration, 0});
        return {};
    };

    if (auto result = enter(root_it->second); !result) {
        return std::unexpected(result.error());
    }
    while (!stack.empty()) {
        auto& frame = stack.back();
        const auto* declaration = frame.declaration;
        if (frame.next_base < declaration->extends.size()) {
            const auto& base_name = declaration->extends[frame.next_base++];
            const auto base = declarations.find(base_name);
            if (base == declarations.end()) {
                return std::unexpected(error(declaration->location,
                    "unknown base interface of " + declaration->name + ": " + base_name));
            }
            const auto state = states.find(base->second);
            if (state != states.end()) {
                if (state->second == State::visiting) {
                    std::string cycle;
                    auto start = std::find_if(stack.begin(), stack.end(),
                        [&](const Frame& item) { return item.declaration == base->second; });
                    for (auto it = start; it != stack.end(); ++it) {
                        if (!cycle.empty()) cycle += " -> ";
                        cycle += it->declaration->name;
                    }
                    cycle += " -> " + base_name;
                    return std::unexpected(error(declaration->location,
                        "interface inheritance cycle: " + cycle));
                }
                continue;
            }
            if (auto result = enter(base->second); !result) {
                return std::unexpected(result.error());
            }
            continue;
        }

        std::vector<const InterfaceModel::Method*> ordered;
        ordered.reserve(declaration->methods.size());
        for (const auto& method : declaration->methods) ordered.push_back(&method);
        std::sort(ordered.begin(), ordered.end(), [](const auto* a, const auto* b) {
            return a->ordinal < b->ordinal;
        });
        for (const auto* method : ordered) {
            index.entries_.push_back(Entry{declaration->name, *method});
        }
        states[declaration] = State::complete;
        stack.pop_back();
    }
    return index;
}

} // namespace cx::model::capnp::interface_index
