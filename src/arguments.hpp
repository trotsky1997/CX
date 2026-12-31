// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include "cli_stable_append.hpp"
#include "cli_argument_lists.hpp"
#include <string_view>
#include "cli_destination.hpp"
#include "cli_catalog_selection.hpp"
#include "cli_invalid.hpp"
#include "cli_boolean_value.hpp"

namespace cx::cli {

// One declaration drives argument validation, terminal help and cx-cli/2.
// Bindings refer to the calling thread's Options object for this one parse.
struct Field {
    enum class Check { any, choices, range, positive, nonnegative };
    CliDestination destination;
    string name, alias, description;
    bool mandatory = false, repeated = false, variadic = false;
    int arity = 1;
    char separator = 0;
    Check rule = Check::any;
    int low = 0, high = 0;
    Strings allowed;
    std::vector<const Field *> conflicts, prerequisites;
    size_t supplied = 0;

    Field() = default;
    Field(string names, CliDestination target, string help_text);
    bool positional() const { return !name.starts_with('-'); }
    bool flag() const { return arity == 0; }
    bool given() const { return supplied != 0; }
    bool matches(std::string_view key) const {
        return std::string_view(name.data(),name.size()) == key ||
               (!alias.empty() && std::string_view(alias.data(),alias.size()) == key);
    }
    Field *required() {
        mandatory = true;
        return this;
    }
    Field *split(char by) {
        separator = by;
        return this;
    }
    Field *list() {
        variadic = true;
        repeated = true;
        return this;
    }
    Field *times(int n) {
        arity = n;
        return this;
    }
    Field *repeat() {
        repeated = true;
        return this;
    }
    Field *choices(Strings values) {
        rule = Check::choices;
        allowed = std::move(values);
        return this;
    }
    Field *between(int a, int b) {
        rule = Check::range;
        low = a;
        high = b;
        return this;
    }
    Field *positive() {
        rule = Check::positive;
        return this;
    }
    Field *nonnegative() {
        rule = Check::nonnegative;
        return this;
    }
    Field *excludes(const Field *f) {
        if (f != this)
            conflicts.push_back(f);
        return this;
    }
    Field *needs(const Field *f) {
        if (f != this)
            prerequisites.push_back(f);
        return this;
    }
    string type() const;
    void assign(const string &text);
    void validate() const;
};

struct Command {
    string name, description;
    StableAppend<Field> fields;
    Field ignored;
    Command(string title, string text);
    Field *find(std::string_view key);
    Field *flag(const string &key, bool &out, const string &text = {});
    Field *value(const string &key, CliDestination to, const string &text = {});
    template <class T> Field *option(const string &key, T &out, const string &text = {}) {
        return value(key, CliDestination(out), text);
    }
    bool parse(const Strings &args);
    string usage() const;
};

inline void collect_interpreter_overrides(const Command& run, std::set<string>& overrides) {
    for (const auto& field : run.fields) {
        if (!field.given()) continue;
        if (const auto* key = interpreter_override_key(field.name))
            overrides.insert(key);
    }
}

class Catalog {
    string selection,groupSelection;
    Command skipped{"", ""};

  public:
    StableAppend<Command> commands;
    explicit Catalog(std::string_view name,std::string_view group={})
        : selection(catalog_selection_copy(name)),groupSelection(catalog_selection_copy(group)) {}
    Command *command(const string &name, const string &help_text);
    Command &selected(const string &name);
    string usage() const;
};
} // namespace cx::cli
