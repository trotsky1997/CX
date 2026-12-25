// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "migration_ir.hpp"

namespace cx::migration::ninja {
// Logical source lines from LF-normalized Ninja manifest bytes.
struct Line {
    string text;
    Location at;
    bool indent;
};
std::vector<Line> logical_lines(const string &text, const string &file);
struct Rule {
    string name;
    Location at;
    Variables fields;
    std::map<string, Location> field_origins;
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
    std::map<string, Location> local_origins, dyndep_inputs, dyndep_outputs;
    Json dyndep_material = Json::object();
    Strings outputs, implicit_outputs, inputs, implicit, order, validations;
    bool phony() const { return !rule; }
    string get(const string &key, bool escape = true) const;
    Strings arguments() const;
    Location binding_origin(const string& key) const;
};
struct File {
    std::map<string, std::shared_ptr<Edge>> by_output;
    std::vector<std::shared_ptr<Edge>> edges;
    std::set<string> pools{"console"};
    Strings defaults;
    string profile;
    // Original build-tree spelling -> root-relative captured material.
    Variables dyndep_materials;
};
Graph lower_graph(Context &, const File &);
File parse(Context&);
string normalize(const string &s, const Location &at);
} // namespace cx::migration::ninja
