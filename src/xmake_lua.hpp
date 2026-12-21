// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "migration_ir.hpp"
#include <deque>

namespace cx::migration::xmake {
// The description language is parsed into immutable syntax. There is no
// Lua VM, bytecode loader, native module resolution or process execution.
enum class Tag {
    block,
    local,
    assign,
    define,
    condition,
    numeric,
    iterator,
    loop,
    repeat,
    leave,
    stop,
    variable,
    literal,
    number,
    boolean,
    none,
    table,
    pair,
    index,
    function,
    call,
    method,
    unary,
    binary,
    varargs
};
struct Node {
    Tag tag;
    Location at;
    string text;
    std::vector<Node> children;
    Strings names;
    unsigned height = 1;
    Node(Tag tag, Location where, string text = {})
        : tag(tag), at(std::move(where)), text(std::move(text)) {}
    void add(Node node);
};
Node parse(const string &file, const string &text, Context &ctx);

struct Table;
struct Closure;
struct Value {
    enum Kind { nil, boolean, number, literal, table, function, builtin } kind = nil;
    double numeric = 0;
    string text;
    Table *items = nullptr;
    Closure *closure = nullptr;
    Value() = default;
    explicit Value(bool b) : kind(boolean), numeric(b) {}
    explicit Value(double n) : kind(number), numeric(n) {}
    explicit Value(string s, Kind k = literal) : kind(k), text(std::move(s)) {}
    explicit Value(Table *t) : kind(table), items(t) {}
    explicit Value(Closure *f) : kind(function), closure(f) {}
    bool truth() const { return kind != nil && (kind != boolean || numeric); }
    bool operator==(const Value &) const = default;
    string str(const Location &at) const;
    double num(const Location &at) const;
    int integer(const Location &at) const;
    Table &as_table(const Location &at) const;
};
using Values = std::vector<Value>;
struct Table {
    Values sequence;
    std::map<string, Value> fields;
};
struct Env {
    Env *outer = nullptr;
    unsigned level = 0;
    std::map<string, Value> names;
    std::optional<Values> rest;
    Value *find(const string &name);
};
struct Closure {
    const Node *syntax;
    Env *lexical;
};
struct Flow {
    enum Action { next, stop, leave } action = next;
    Value value;
};
void arity(const string &, const Values &, size_t min, size_t max, const Location &);
class Evaluator {
    // Arena lifetimes cover a single configuration. Cycles in tables and
    // lexical closures do not keep memory alive after a migration.
    std::deque<Table> tables;
    std::deque<Env> frames;
    std::deque<Closure> functions;
    Env globals;
    int depth = 0;
    std::size_t allocated = 0;
    Env *scope(Env *, const Location &);
    Value eval(const Node &, Env *);
    Values arguments(const Node &, size_t, Env *);
    void assign(const Node &, Env *, const Value &);
    Flow block(const Node &, Env *, Env **tail = nullptr);
    Value call(const string &, const Values &, const Location &);
    virtual Value builtin(const string &, const Values &, const Location &) = 0;

  protected:
    Context &ctx;
    explicit Evaluator(Context &context) : ctx(context) {}
    Table &make_table(const Location &);
    Value sequence(const Strings &, const Location &);
    Value invoke(const Value &, const Values &, const Location &);
    void execute(const Node &);
    void charge(const Location &, size_t);
};
} // namespace cx::migration::xmake
