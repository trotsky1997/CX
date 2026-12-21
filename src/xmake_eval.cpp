// SPDX-License-Identifier: Apache-2.0
#include "xmake_lua.hpp"
#include <charconv>
#include <cmath>
#include <limits>

namespace cx::migration::xmake {
namespace {
double numeric(const string &s, const Location &at) {
    auto last = s.data() + s.size();
    if (s.starts_with("0x") || s.starts_with("0X")) {
        unsigned long long n = 0;
        auto [end, error] = std::from_chars(s.data() + 2, last, n, 16);
        if (error != std::errc{} || end != last || n > 9007199254740991ULL)
            at.error("invalid or oversized integer literal", "value");
        return static_cast<double>(n);
    }
    double n = 0;
    auto [end, error] = std::from_chars(s.data(), last, n);
    if (error != std::errc{} || end != last || !std::isfinite(n) ||
        std::abs(n) > 9007199254740991.0)
        at.error("invalid or oversized Lua number", "value");
    return n;
}
bool less(const Value &a, const Value &b, const Location &at) {
    if (a.kind == Value::literal && b.kind == Value::literal)
        return a.text < b.text;
    return a.num(at) < b.num(at);
}
Value binary(const string &op, const Value &a, const Value &b, const Location &at) {
    if (op == "==" || op == "~=")
        return Value((op == "==") == (a == b));
    if (op == "<" || op == ">=")
        return Value((op == "<") == less(a, b, at));
    if (op == ">" || op == "<=")
        return Value((op == ">") == less(b, a, at));
    if (op == "..") {
        if (a.kind == Value::boolean || b.kind == Value::boolean)
            at.error("cannot concatenate boolean values in Lua", "value");
        return Value(a.str(at) + b.str(at));
    }
    auto x = a.num(at), y = b.num(at);
    if ((op == "/" || op == "//" || op == "%") && y == 0)
        at.error("Lua division by zero", "value");
    double n = op == "+"    ? x + y
               : op == "-"  ? x - y
               : op == "*"  ? x * y
               : op == "/"  ? x / y
               : op == "//" ? std::floor(x / y)
               : op == "%"  ? x - std::floor(x / y) * y
                            : std::pow(x, y);
    if (!std::isfinite(n) || std::abs(n) > 9007199254740991.0)
        at.error("Lua arithmetic result out of range", "value");
    return Value(n);
}
void set(Table &t, const Value &key, const Value &value, const Location &at) {
    if (key.kind == Value::literal) {
        if (value.kind == Value::nil)
            t.fields.erase(key.text);
        else
            t.fields[key.text] = value;
        return;
    }
    int n = key.integer(at);
    if (n < 1 || static_cast<size_t>(n) > t.sequence.size() + 1)
        at.error("sparse Lua table indices are unsupported", "value");
    if (static_cast<size_t>(n) > t.sequence.size())
        t.sequence.push_back(value);
    else
        t.sequence[n - 1] = value;
}
Value get(const Table &t, const Value &key, const Location &at) {
    if (key.kind == Value::literal)
        return t.fields.contains(key.text) ? t.fields.at(key.text) : Value{};
    int n = key.integer(at);
    return n >= 1 && static_cast<size_t>(n) <= t.sequence.size() ? t.sequence[n - 1] : Value{};
}
} // namespace

void arity(const string &name, const Values &args, size_t min, size_t max, const Location &at) {
    if (args.size() < min || args.size() > max)
        at.error("wrong argument count for " + name + "()", "syntax");
}
string Value::str(const Location &at) const {
    if (kind == literal)
        return text;
    if (kind == boolean)
        return numeric ? "true" : "false";
    if (kind == number) {
        char out[64];
        auto [p, ec] = std::to_chars(out, out + sizeof(out), numeric);
        if (ec == std::errc{})
            return string(out, p);
    }
    at.error("expected a Lua scalar value", "value");
}
double Value::num(const Location &at) const {
    if (kind != number)
        at.error("expected a Lua number", "value");
    return numeric;
}
int Value::integer(const Location &at) const {
    auto n = num(at);
    if (n < std::numeric_limits<int>::min() || n > std::numeric_limits<int>::max() ||
        std::trunc(n) != n)
        at.error("expected a signed integer", "value");
    return static_cast<int>(n);
}
Table &Value::as_table(const Location &at) const {
    if (kind != table)
        at.error("expected a Lua table", "value");
    return *items;
}
Value *Env::find(const string &name) {
    for (Env *p = this; p; p = p->outer)
        if (auto it = p->names.find(name); it != p->names.end())
            return &it->second;
    return nullptr;
}
void Evaluator::charge(const Location &at, size_t size) {
    ctx.tick(at, 1 + size / 64);
    if (size > 8 * 1024 * 1024 || (allocated += size) > 64 * 1024 * 1024)
        at.error("xmake.lua value expansion exceeded its budget", "limit");
}
Env *Evaluator::scope(Env *outer, const Location &at) {
    if ((outer && outer->level >= 1024) || frames.size() >= 60000)
        at.error("Lua scope or iteration limit exceeded", "limit");
    charge(at, sizeof(Env));
    auto &e = frames.emplace_back();
    e.outer = outer;
    e.level = outer ? outer->level + 1 : 0;
    return &e;
}
Table &Evaluator::make_table(const Location &at) {
    charge(at, sizeof(Table));
    return tables.emplace_back();
}
Value Evaluator::sequence(const Strings &names, const Location &at) {
    auto &t = make_table(at);
    for (auto &s : names) {
        charge(at, sizeof(Value) + s.size());
        t.sequence.emplace_back(s);
    }
    return Value(&t);
}
Values Evaluator::arguments(const Node &node, size_t first, Env *env) {
    Values values;
    auto append = [&](const Values &extra) {
        for (const auto &v : extra) {
            charge(node.at, sizeof(Value) + v.text.size());
            values.push_back(v);
        }
    };
    for (size_t i = first; i < node.children.size(); ++i) {
        const auto &arg = node.children[i];
        if (arg.tag == Tag::varargs && i + 1 == node.children.size()) {
            auto owner = env;
            while (owner && !owner->rest)
                owner = owner->outer;
            if (!owner)
                arg.at.error("unexpected varargs", "scope");
            append(*owner->rest);
        } else {
            auto v = eval(arg, env);
            if (v.kind == Value::table && v.text == "unpack" && i + 1 == node.children.size())
                append(v.items->sequence);
            else
                values.push_back(std::move(v));
        }
    }
    return values;
}
void Evaluator::assign(const Node &node, Env *env, const Value &v) {
    charge(node.at, sizeof(Value) + v.text.size());
    if (node.tag == Tag::variable) {
        if (auto *slot = env->find(node.text))
            *slot = v;
        else
            globals.names[node.text] = v;
    } else {
        auto &t = eval(node.children.at(0), env).as_table(node.at);
        auto key = eval(node.children.at(1), env);
        set(t, key, v, node.at);
    }
}
Value Evaluator::invoke(const Value &callee, const Values &args, const Location &at) {
    if (callee.kind == Value::builtin)
        return call(callee.text, args, at);
    if (callee.kind != Value::function)
        at.error("expected a local Lua function", "command");
    auto &fn = *callee.closure->syntax;
    Env *env = scope(callee.closure->lexical, at);
    for (size_t i = 0; i < fn.names.size(); ++i) {
        if (fn.names[i] == "...") {
            env->rest.emplace(args.begin() + std::min(i, args.size()), args.end());
            break;
        }
        charge(at, sizeof(Value) + fn.names[i].size());
        env->names[fn.names[i]] = i < args.size() ? args[i] : Value{};
    }
    auto flow = block(fn.children.front(), env);
    if (flow.action == Flow::stop)
        at.error("break outside a Lua loop", "scope");
    return flow.value;
}

Value Evaluator::eval(const Node &node, Env *env) {
    auto &at = node.at;
    auto &args = node.children;
    if (++depth > 144)
        at.error("Lua call or expression recursion limit exceeded", "limit");
    auto value = [&]() -> Value {
        switch (node.tag) {
        case Tag::none:
            return {};
        case Tag::boolean:
            return Value(node.text == "true");
        case Tag::number:
            return Value(numeric(node.text, at));
        case Tag::literal:
            return Value(node.text);
        case Tag::variable:
            if (auto *slot = env->find(node.text))
                return *slot;
            if (node.text == "path" || node.text == "os" || node.text == "table" ||
                node.text == "string" || node.text == "math" || node.text == "io")
                return Value(node.text, Value::builtin);
            at.error("unresolved Lua variable " + node.text, "scope");
        case Tag::function:
            charge(at, sizeof(Closure));
            return Value(&functions.emplace_back(Closure{&node, env}));
        case Tag::varargs:
            for (auto *p = env; p; p = p->outer)
                if (p->rest)
                    return p->rest->empty() ? Value{} : p->rest->front();
            at.error("unexpected varargs", "scope");
        case Tag::table: {
            auto &t = make_table(at);
            for (const auto &item : args) {
                if (item.tag == Tag::pair) {
                    auto key = eval(item.children[0], env);
                    auto v = eval(item.children[1], env);
                    set(t, key, v, item.at);
                } else if (&item == &args.back()) {
                    auto extra = arguments(node, args.size() - 1, env);
                    t.sequence.insert(t.sequence.end(), extra.begin(), extra.end());
                } else
                    t.sequence.push_back(eval(item, env));
            }
            return Value(&t);
        }
        case Tag::index: {
            auto obj = eval(args[0], env);
            auto key = eval(args[1], env);
            if (obj.kind == Value::builtin && key.kind == Value::literal)
                return Value(obj.text + "." + key.text, Value::builtin);
            return get(obj.as_table(at), key, at);
        }
        case Tag::call: {
            auto &head = args[0];
            Value f = head.tag == Tag::variable && !env->find(head.text)
                          ? Value(head.text, Value::builtin)
                          : eval(head, env);
            auto values = arguments(node, 1, env);
            return invoke(f, values, at);
        }
        case Tag::method: {
            auto self = eval(args.front(), env);
            if (self.kind != Value::literal)
                at.error("only string methods are allowed in the description", "command");
            auto values = arguments(node, 1, env);
            values.insert(values.begin(), std::move(self));
            return call("string." + node.text, values, at);
        }
        case Tag::unary: {
            auto operand = eval(args.front(), env);
            if (node.text == "not")
                return Value(!operand.truth());
            if (node.text == "-")
                return Value(-operand.num(at));
            return Value(static_cast<double>(operand.kind == Value::literal
                                                 ? operand.text.size()
                                                 : operand.as_table(at).sequence.size()));
        }
        case Tag::binary: {
            auto lhs = eval(args[0], env);
            if (node.text == "and")
                return lhs.truth() ? eval(args[1], env) : lhs;
            if (node.text == "or")
                return lhs.truth() ? lhs : eval(args[1], env);
            return binary(node.text, lhs, eval(args[1], env), at);
        }
        default:
            at.error("unexpected Lua expression", "syntax");
        }
    }();
    --depth;
    charge(at, sizeof(Value) + value.text.size());
    return value;
}

Flow Evaluator::block(const Node &node, Env *env, Env **tail) {
    for (auto &s : node.children) {
        const auto &args = s.children;
        auto &at = s.at;
        ctx.tick(at);
        switch (s.tag) {
        case Tag::stop:
            return {Flow::stop, {}};
        case Tag::leave:
            return {Flow::leave, args.empty() ? Value{} : eval(args[0], env)};
        case Tag::local: {
            auto values = arguments(s, 0, env);
            env = scope(env, at);
            for (size_t i = 0; i < s.names.size(); ++i) {
                charge(at, sizeof(Value) + s.names[i].size());
                env->names[s.names[i]] = i < values.size() ? values[i] : Value{};
            }
            break;
        }
        case Tag::define: {
            if (!s.names.empty())
                env = scope(env, at);
            auto fn = eval(args[0], env);
            if (!s.names.empty())
                env->names[s.text] = fn;
            else if (auto *slot = env->find(s.text))
                *slot = fn;
            else
                globals.names[s.text] = fn;
            break;
        }
        case Tag::assign: {
            auto values = arguments(s, 1, env);
            for (size_t i = 0; i < args[0].children.size(); ++i)
                assign(args[0].children[i], env, i < values.size() ? values[i] : Value{});
            break;
        }
        case Tag::block: {
            auto flow = block(s, scope(env, at));
            if (flow.action != Flow::next)
                return flow;
            break;
        }
        case Tag::condition:
            for (size_t i = 0; i < args.size(); i += 2) {
                if (i + 1 < args.size() && !eval(args[i], env).truth())
                    continue;
                auto flow = block(args[std::min(i + 1, args.size() - 1)], scope(env, at));
                if (flow.action != Flow::next)
                    return flow;
                break;
            }
            break;
        case Tag::numeric: {
            double begin = eval(args[0], env).num(at);
            double last = eval(args[1], env).num(at);
            double step = args.size() == 4 ? eval(args[2], env).num(at) : 1;
            if (step == 0)
                at.error("numeric for step is zero", "value");
            for (double i = begin; step > 0 ? i <= last : i >= last; i += step) {
                auto iteration = scope(env, at);
                iteration->names[s.names[0]] = Value(i);
                auto flow = block(args.back(), iteration);
                if (flow.action == Flow::leave)
                    return flow;
                if (flow.action == Flow::stop)
                    break;
            }
            break;
        }
        case Tag::iterator: {
            auto range = eval(args[0], env);
            if (range.kind != Value::table || (range.text != "ipairs" && range.text != "pairs"))
                at.error("use ipairs() or pairs() to iterate over a Lua table", "command");
            auto &t = *range.items;
            std::vector<std::pair<Value, Value>> rows;
            auto row = [&](Value k, const Value &v) {
                charge(at, sizeof(Value) * 2 + k.text.size() + v.text.size());
                rows.emplace_back(std::move(k), v);
            };
            for (size_t i = 0; i < t.sequence.size(); ++i) {
                if (range.text == "ipairs" && t.sequence[i].kind == Value::nil)
                    break;
                if (t.sequence[i].kind != Value::nil)
                    row(Value(static_cast<double>(i + 1)), t.sequence[i]);
            }
            if (range.text == "pairs") {
                if (t.fields.size() > 1)
                    ctx.note("Named pairs() keys are visited in sorted order. Use ipairs() on an "
                             "array when their order affects compilation or linking.");
                for (auto &[k, v] : t.fields)
                    row(Value(k), v);
            }
            for (auto &[k, v] : rows) {
                auto iteration = scope(env, at);
                for (size_t i = 0; i < s.names.size(); ++i)
                    iteration->names[s.names[i]] = i == 0 ? k : i == 1 ? v : Value{};
                auto flow = block(args.back(), iteration);
                if (flow.action == Flow::leave)
                    return flow;
                if (flow.action == Flow::stop)
                    break;
            }
            break;
        }
        case Tag::loop:
        case Tag::repeat:
            while (s.tag == Tag::repeat || eval(args.front(), env).truth()) {
                auto iteration = scope(env, at);
                auto flow =
                    block(s.tag == Tag::repeat ? args.front() : args.back(), iteration, &iteration);
                if (flow.action == Flow::leave)
                    return flow;
                if (flow.action == Flow::stop ||
                    (s.tag == Tag::repeat && eval(args.back(), iteration).truth()))
                    break;
            }
            break;
        default:
            (void)eval(s, env);
        }
    }
    // repeat ... until evaluates its condition inside the iteration's lexical scope.
    if (tail)
        *tail = env;
    return {};
}
void Evaluator::execute(const Node &node) {
    if (block(node, scope(&globals, node.at)).action == Flow::stop)
        node.at.error("break outside a Lua loop", "scope");
}

Value Evaluator::call(const string &name, const Values &args, const Location &at) {
    auto require = [&](size_t min, size_t max) { arity(name, args, min, max, at); };
    if (name == "pairs" || name == "ipairs" || name == "table.unpack" || name == "unpack") {
        require(1, 1);
        Value result(&args[0].as_table(at));
        result.text = name == "table.unpack" ? "unpack" : name;
        return result;
    }
    if (name == "tostring" || name == "tonumber" || name == "type") {
        require(1, 1);
        auto &v = args[0];
        if (name == "type") {
            static constexpr const char *names[] = {"nil",   "boolean",  "number",  "string",
                                                    "table", "function", "function"};
            return Value(string(names[v.kind]));
        }
        if (name == "tonumber")
            return Value(numeric(v.str(at), at));
        return Value(v.kind == Value::nil ? string("nil") : v.str(at));
    }
    if (name == "assert" || name == "error") {
        require(1, 2);
        if (name == "error" || !args[0].truth())
            at.error("project raised a Lua " + name + "()", "project");
        return args[0];
    }
    if (name == "math.floor" || name == "math.ceil" || name == "math.abs") {
        require(1, 1);
        auto n = args[0].num(at);
        return Value(name == "math.floor"  ? std::floor(n)
                     : name == "math.ceil" ? std::ceil(n)
                                           : std::abs(n));
    }
    if (name == "table.insert") {
        require(2, 3);
        auto &t = args[0].as_table(at);
        int pos = args.size() == 3 ? args[1].integer(at) : static_cast<int>(t.sequence.size() + 1);
        if (pos < 1 || static_cast<size_t>(pos) > t.sequence.size() + 1)
            at.error("table.insert index out of range", "value");
        ctx.tick(at, t.sequence.size() + 1 - pos);
        charge(at, sizeof(Value) + args.back().text.size());
        t.sequence.insert(t.sequence.begin() + pos - 1, args.back());
        return {};
    }
    if (name == "table.remove") {
        require(1, 2);
        auto &seq = args[0].as_table(at).sequence;
        int pos = args.size() == 2 ? args[1].integer(at) : static_cast<int>(seq.size());
        if (seq.empty() && !pos)
            return {};
        if (pos < 1 || static_cast<size_t>(pos) > seq.size())
            at.error("table.remove index out of range", "value");
        ctx.tick(at, seq.size() + 1 - pos);
        auto value = seq[pos - 1];
        seq.erase(seq.begin() + pos - 1);
        return value;
    }
    if (name == "table.concat") {
        require(1, 2);
        auto &t = args[0].as_table(at);
        auto sep = args.size() > 1 ? args[1].str(at) : string{};
        string result;
        for (size_t i = 0; i < t.sequence.size(); ++i) {
            auto value = t.sequence[i].str(at);
            charge(at, value.size() + sep.size());
            if (i)
                result += sep;
            result += value;
        }
        return Value(std::move(result));
    }
    if (name == "table.join") {
        auto &result = make_table(at);
        auto append = [&](const Value &item) {
            charge(at, sizeof(Value) + item.text.size());
            result.sequence.push_back(item);
        };
        for (const auto &v : args) {
            if (v.kind != Value::table)
                append(v);
            else {
                if (!v.items->fields.empty())
                    at.error("table.join requires array values", "value");
                for (auto &item : v.items->sequence)
                    append(item);
            }
        }
        return Value(&result);
    }
    if (name == "table.sort") {
        require(1, 1);
        auto &seq = args[0].as_table(at).sequence;
        std::sort(seq.begin(), seq.end(), [&](const Value &a, const Value &b) {
            ctx.tick(at);
            return less(a, b, at);
        });
        return {};
    }
    if (name == "string.upper" || name == "string.lower" || name == "string.len") {
        require(1, 1);
        auto v = args[0].str(at);
        if (name == "string.len")
            return Value(static_cast<double>(v.size()));
        return Value(name == "string.upper" ? upper(v) : lower(v));
    }
    if (name == "string.startswith" || name == "string.endswith") {
        require(2, 2);
        auto v = args[0].str(at), prefix = args[1].str(at);
        return Value(name == "string.startswith" ? v.starts_with(prefix) : v.ends_with(prefix));
    }
    if (name == "string.sub") {
        require(2, 3);
        auto s = args[0].str(at);
        int n = static_cast<int>(s.size());
        auto index = [&](int i) { return i < 0 ? n + 1 + i : i; };
        int first = std::max(1, index(args[1].integer(at)));
        int last = args.size() == 3 ? std::min(n, index(args[2].integer(at))) : n;
        return Value(last < first ? string{} : s.substr(first - 1, last - first + 1));
    }
    if (name == "string.format" || name == "format") {
        require(1, 1000);
        auto format = args[0].str(at);
        string text;
        size_t next = 1;
        for (size_t i = 0; i < format.size(); ++i) {
            if (format[i] != '%') {
                text += format[i];
                continue;
            }
            if (++i < format.size() && format[i] == '%') {
                text += '%';
                continue;
            }
            if (next == args.size())
                at.error("missing argument to string.format", "value");
            auto begin = i;
            while (i < format.size() && format[i] >= '0' && format[i] <= '9')
                ++i;
            int width = i == begin ? 0 : number(format.substr(begin, i - begin), at, 0, 1024);
            if (i >= format.size() || std::string_view("sdi").find(format[i]) == string::npos)
                at.error("unsupported conversion in string.format", "value");
            auto &arg = args[next++];
            auto value = format[i] == 's' ? arg.str(at) : std::to_string(arg.integer(at));
            if (static_cast<int>(value.size()) < width) {
                bool zero = format[begin] == '0' && format[i] != 's';
                size_t offset = zero && value.starts_with('-') ? 1 : 0;
                value.insert(offset, static_cast<size_t>(width) - value.size(), zero ? '0' : ' ');
            }
            charge(at, value.size());
            text += value;
        }
        return Value(std::move(text));
    }
    return builtin(name, args, at);
}
} // namespace cx::migration::xmake
