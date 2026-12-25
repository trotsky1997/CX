// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <array>
#include <bitset>

namespace cx::migration::cmake {
namespace {
// A bounded ordered NFA. Backtracking a regular expression supplied by a
// project over an entire upstream header can otherwise dominate migration.
enum Op { begin_line, end_line, save, choice, consume, accept };
struct State {
    Op op;
    int next = -1, other = -1;
    std::bitset<256> chars{};
};
struct Part {
    int first = -1, last = -1;
};
struct Regex {
    const string &pattern;
    const Location &at;
    Context &ctx;
    size_t off = 0;
    int groups = 0;
    std::vector<State> states;
    char peek() const { return off == pattern.size() ? 0 : pattern[off]; }
    char literal() {
        if (peek() == '\\')
            ++off;
        if (!peek())
            at.error("missing literal in MATCHES", "regex");
        return pattern[off++];
    }
    int add(State s) {
        if (states.size() > 2048)
            at.error("regular expression exceeds limit", "limit");
        states.push_back(s);
        return static_cast<int>(states.size() - 1);
    }
    Part atom() {
        int a = -1, b = -1;
        char c = peek();
        ++off;
        if (c == '(') {
            if (++groups > 9)
                at.error("more than nine regex groups", "regex");
            int index = groups * 2;
            auto body = expression();
            if (peek() != ')')
                at.error("unclosed regular expression group", "regex");
            ++off;
            a = add({save, body.first, index});
            b = add({save, -1, index + 1});
            states[body.last].next = b;
        } else if (c == '^' || c == '$') {
            a = b = add({c == '^' ? begin_line : end_line});
        } else {
            State s{consume};
            if (c == '.')
                s.chars.set();
            else if (c == '[') {
                bool inverse = peek() == '^';
                if (inverse)
                    ++off;
                bool first = true;
                while (peek() && (peek() != ']' || first)) {
                    first = false;
                    int start = static_cast<unsigned char>(literal()), end = start;
                    if (peek() == '-' && off + 1 < pattern.size() && pattern[off + 1] != ']') {
                        ++off;
                        end = static_cast<unsigned char>(literal());
                    }
                    if (end < start)
                        at.error("reversed regex character range", "regex");
                    for (int x = start; x <= end; ++x)
                        s.chars.set(x);
                }
                if (peek() != ']')
                    at.error("unterminated regex character class", "regex");
                ++off;
                if (inverse)
                    s.chars.flip();
            } else {
                if (c == '+' || c == '?' || c == '*')
                    at.error("unexpected regex repetition", "regex");
                --off;
                s.chars.set(static_cast<unsigned char>(literal()));
            }
            a = b = add(std::move(s));
        }
        c = peek();
        if (c == '?' || c == '+' || c == '*') {
            ++off;
            int tail = add({save, -1, -1});
            int repeat = add({choice, a, tail});
            states[b].next = c == '?' ? tail : repeat;
            if (c != '+')
                a = repeat;
            b = tail;
        }
        return {a, b};
    }
    Part sequence() {
        int start = add({save, -1, -1}), last = start;
        while (peek() && peek() != '|' && peek() != ')') {
            auto p = atom();
            states[last].next = p.first;
            last = p.last;
        }
        return {start, last};
    }
    Part expression() {
        auto v = sequence();
        while (peek() == '|') {
            ++off;
            auto rhs = sequence();
            int first = add({choice, v.first, rhs.first}), last = add({save, -1, -1});
            states[v.last].next = states[rhs.last].next = last;
            v = {first, last};
        }
        return v;
    }
    Match run(const string &text) {
        auto program = expression();
        if (peek())
            at.error("unexpected ')' in regular expression", "regex");
        int success = add({accept});
        states[program.last].next = success;
        struct Thread {
            int id;
            std::array<int, 20> ranges;
        };
        std::vector<Thread> current, next, stack;
        std::vector<int> visited(states.size(), -1);
        Match result;
        std::array<int, 20> captures{};
        for (int i = 0; i <= static_cast<int>(text.size()); ++i) {
            if (result.start == string::npos) {
                Thread fresh{program.first, {}};
                fresh.ranges.fill(-1);
                fresh.ranges[0] = i;
                current.push_back(fresh);
            }
            if (current.empty())
                break;
            stack.assign(current.rbegin(), current.rend());
            next.clear();
            while (!stack.empty()) {
                auto t = stack.back();
                stack.pop_back();
                if (visited[t.id] == i)
                    continue;
                visited[t.id] = i;
                ctx.tick(at);
                auto &s = states[t.id];
                if (s.op == accept) {
                    t.ranges[1] = i;
                    result.start = t.ranges[0];
                    result.size = i - result.start;
                    captures = t.ranges;
                    break;
                }
                t.id = s.next;
                if (s.op == consume) {
                    if (i < static_cast<int>(text.size()) &&
                        s.chars.test(static_cast<unsigned char>(text[i])))
                        next.push_back(t);
                    continue;
                }
                if (s.op == begin_line && i != 0)
                    continue;
                if (s.op == end_line && i != static_cast<int>(text.size()))
                    continue;
                if (s.op == save && s.other >= 0)
                    t.ranges[s.other] = i;
                if (s.op == choice)
                    stack.push_back({s.other, t.ranges});
                stack.push_back(t);
            }
            current.swap(next);
        }
        // Greedy repetitions may accept at every byte. Materialize only the final captures.
        if (result.start != string::npos)
            for (int n = 0; n <= groups; ++n) {
                auto b = captures[2 * n], e = captures[2 * n + 1];
                result.present.push_back(b >= 0 && e >= b);
                result.groups.push_back(b >= 0 && e >= b ? text.substr(b, e - b) : "");
            }
        return result;
    }
};
} // namespace
Match match(const string &pattern, const string &value, const Location &at, Context &ctx) {
    if (pattern.size() > 4096 || value.size() > 16 * 1024 * 1024)
        at.error("regular expression input exceeds size limit", "limit");
    return Regex{pattern, at, ctx, 0, 0, {}}.run(value);
}
void save_match(Scope &scope, const Match &m) {
    for (unsigned i = 0; i < 10; ++i) {
        auto name = "CMAKE_MATCH_" + std::to_string(i);
        if (i < m.groups.size())
            scope.put(name, m.groups[i]);
        else
            scope.vars.erase(name);
    }
    scope.put("CMAKE_MATCH_COUNT", std::to_string(m.groups.empty() ? 0 : m.groups.size() - 1));
}
} // namespace cx::migration::cmake
