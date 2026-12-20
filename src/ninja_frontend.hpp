// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "migration_ir.hpp"

namespace cx::migration::ninja {
struct Rule {
    string name;
    Location at;
    Variables fields;
};
struct Scope {
    Variables bindings;
    std::map<string, std::shared_ptr<const Rule>> rules;
    std::shared_ptr<Scope> parent;
    string get(const string &key) const;
    std::shared_ptr<const Rule> find(const string &key) const;
};
struct Edge {
    Location at;
    std::shared_ptr<const Rule> rule;
    std::shared_ptr<const Scope> env;
    Variables local;
    Strings outputs, implicit_outputs, inputs, implicit, order, validations;
    bool phony() const { return !rule; }
    string get(const string &key, bool escape = true) const;
    Strings arguments() const;
};
struct File {
    std::map<string, std::shared_ptr<Edge>> by_output;
    std::vector<std::shared_ptr<Edge>> edges;
    std::set<string> pools{"console"};
    Strings defaults;
    string profile;
};
Graph lower_graph(Context &, const File &);
string normalize(const string &s, const Location &at);
} // namespace cx::migration::ninja
