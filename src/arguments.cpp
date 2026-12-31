// SPDX-License-Identifier: Apache-2.0
#include "arguments.hpp"
#include "cli_paths.hpp"
#include <algorithm>
#if __STDC_HOSTED__
#include <charconv>
#else
#include <cerrno>
#include <cstdlib>
#endif
#include <limits>
#include <cmath>
#include <type_traits>
#include <stdexcept>

namespace cx::cli {
namespace {
string joined(const Strings &s, char delimiter) {
    string output;
    for (const auto &x : s) {
        if (!output.empty())
            output += delimiter;
        output += x;
    }
    return output;
}
string interval(int lo, int hi) {
    return "[" + std::to_string(lo) + " - " + std::to_string(hi) + "]";
}
std::string_view argument_view(const string& value) {
    return std::string_view(value.data(), value.size());
}

template <class T>
bool number(const std::string& text, T& result) {
    static_assert(std::numeric_limits<T>::is_integer && std::numeric_limits<T>::digits >= 8);
    if (text.empty()) return false;
    size_t i = 0;
    bool negative = false;
    if (text[0] == '+' || text[0] == '-') {
        negative = text[0] == '-';
        if (++i == text.size() || (negative && !std::numeric_limits<T>::is_signed)) return false;
    }
    using U = unsigned long long;
    U limit = static_cast<U>(std::numeric_limits<T>::max());
    if constexpr (std::numeric_limits<T>::is_signed)
        if (negative) ++limit;
    U value = 0;
    for (; i < text.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(text[i]);
        if (c < '0' || c > '9') return false;
        U digit = static_cast<U>(c - '0');
        if (value > (limit - digit) / 10) return false;
        value = static_cast<U>(value * 10 + digit);
    }
    if constexpr (std::numeric_limits<T>::is_signed) {
        if (negative) {
            result = value == limit ? std::numeric_limits<T>::min() : -static_cast<T>(value);
            return true;
        }
    }
    result = static_cast<T>(value);
    return true;
}

bool number(const string& text, double& result) {
    if (text.empty()) return false;
#if __STDC_HOSTED__
    const auto* first = text.data();
    const auto* last = first + text.size();
    if (*first == '+' && (++first == last || *first == '-')) return false;
    double parsed = 0;
    const auto [end, ec] = std::from_chars(first, last, parsed);
    if (ec != std::errc{} || end != last || !std::isfinite(parsed)) return false;
#else
    // The selected runtime owns a locale-independent, correctly rounded
    // strtod. Exclude its whitespace, hex and special-value extensions.
    for (char c : text)
        if ((c < '0' || c > '9') && c != '+' && c != '-' && c != '.' && c != 'e' && c != 'E')
            return false;
    const int saved = errno;
    errno = 0;
    char* end = nullptr;
    const double parsed = std::strtod(text.c_str(), &end);
    const int error = errno;
    errno = saved;
    // The Native converter also sets ERANGE for nonzero subnormals.
    if (end != text.c_str() + text.size() || !std::isfinite(parsed) ||
        (error && (error != ERANGE || parsed == 0))) return false;
#endif
    result = parsed;
    return true;
}
[[noreturn]] void usage_error(int code, string message) { throw Invalid{code, std::move(message)}; }
template <class T> void assign_unsigned(const Field &field, const string &value, T &destination) {
    T x = 0;
    // Compare with signed declaration bounds without narrowing a large count.
    if (!number(value, x) || (x == 0 && field.rule == Field::Check::positive) ||
        (field.rule == Field::Check::range &&
         (field.high < 0 || x > static_cast<unsigned>(field.high) ||
          (field.low > 0 && x < static_cast<unsigned>(field.low)))))
        usage_error(105, field.name + " expects " + field.type());
    destination = x;
}
void line(string &output, string key, const string &text) {
    constexpr size_t pad = 30;
    output += "  " + key;
    if (!text.empty()) {
        if (key.size() + 3 > pad)
            output += '\n' + string(pad, ' ');
        else
            output += string(pad - key.size() - 2, ' ');
        output += text;
    }
    output += '\n';
}
} // namespace
Field::Field(string names, CliDestination target, string help_text)
    : destination(target), description(std::move(help_text)) {
    auto pos = names.find(',');
    if (pos != string::npos) {
        alias = names.substr(0, pos);
        names.erase(0, pos + 1);
    }
    name = std::move(names);
    if (name.empty() || (!alias.empty() && (alias.size() != 2 || alias.front() != '-')))
        throw std::logic_error("invalid CLI declaration");
    if (target.kind()==CliDestination::Kind::boolean || target.kind()==CliDestination::Kind::none)
        arity = 0;
}
string Field::type() const {
    if (flag())
        return "flag";
    string base = destination.kind()==CliDestination::Kind::signed_int             ? "INT"
                  : (destination.kind()==CliDestination::Kind::unsigned_int ||
                     destination.kind()==CliDestination::Kind::unsigned64 ||
                     destination.kind()==CliDestination::Kind::size)      ? "UINT"
                  : destination.kind()==CliDestination::Kind::real        ? "FLOAT"
                                                                         : "TEXT";
    switch (rule) {
    case Check::choices:
        return base + ":{" + joined(allowed, ',') + "}";
    case Check::range:
        return base + (destination.kind() == CliDestination::Kind::real ? ":FLOAT in " : ":INT in ") +
               interval(low, high);
    case Check::positive:
        return base + ":POSITIVE";
    case Check::nonnegative:
        return base + ":NONNEGATIVE";
    case Check::any:
        return base;
    }
    return base;
}
void Field::assign(const string &v) {
    if (rule == Check::choices && std::find(allowed.begin(), allowed.end(), v) == allowed.end())
        usage_error(105, name + ": " + v + " not in {" + joined(allowed, ',') + "}");
    if (auto p = destination.as_bool()) {
        if (!boolean_value(argument_view(v), *p))
            usage_error(104, name + " expects true or false");
    } else if (auto p = destination.as_text()) {
        *p = v;
    } else if (auto p = destination.as_path()) {
        *p = cx::path(v);
    } else if (auto p = destination.as_texts()) {
        if (!separator)
            p->push_back(v);
        else {
            size_t first = 0;
            for (;;) {
                auto last = v.find(separator, first);
                auto item = v.substr(first, last - first);
                if (item.empty())
                    usage_error(105, name + " contains an empty value");
                p->push_back(std::move(item));
                if (last == string::npos)
                    break;
                first = last + 1;
            }
        }
    } else if (auto p = destination.as_int()) {
        int x = 0;
        bool ok = number(v, x);
        if (rule == Check::range && (!ok || x < low || x > high))
            usage_error(105, name + ": Value " + v + " not in range " + interval(low, high));
        if (rule == Check::positive && (!ok || x <= 0))
            usage_error(105, name + " must be a positive integer");
        if (rule == Check::nonnegative && (!ok || x<0))
            usage_error(105,name+" must be a nonnegative integer");
        if (!ok)
            usage_error(104, name + " expects an integer");
        *p = x;
    } else if (auto p = destination.as_uint()) {
        assign_unsigned(*this, v, *p);
    } else if (auto p = destination.as_uint64()) {
        assign_unsigned(*this, v, *p);
    } else if (auto p = destination.as_size()) {
        assign_unsigned(*this, v, *p);
    } else if (auto p = destination.as_real()) {
        double x = 0;
        if (!number(v, x) || (rule == Check::nonnegative && x < 0) ||
            (rule == Check::positive && x <= 0) || (rule == Check::range && (x < low || x > high)))
            usage_error(105, name + " expects " + type());
        *p = x;
    }
}
void Field::validate() const {
    if (!given()) {
        if (mandatory)
            usage_error(106, name + " is required");
        return;
    }
    for (auto *f : prerequisites)
        if (!f->given())
            usage_error(107, name + " requires " + f->name);
    for (auto *f : conflicts)
        if (f->given())
            usage_error(108, name + " excludes " + f->name);
}

Command::Command(string title, string text) : name(std::move(title)), description(std::move(text)) {
    if (!name.empty())
        fields.emplace_back("-h,--help", CliDestination{}, "Print this help message and exit");
}
Field *Command::find(std::string_view key) {
    for (auto &item : fields)
        if (item.matches(key))
            return &item;
    return nullptr;
}
Field *Command::value(const string &key, CliDestination dst, const string &text) {
    if (name.empty())
        return &ignored;
    return &fields.emplace_back(key, dst, text);
}
Field *Command::flag(const string &key, bool &out, const string &text) {
    return value(key, CliDestination(out), text);
}

// Distinguish "-j4", "-vj4" and "--jobs=4" from program arguments.
// The caller removes everything after "--" before entering this parser.
bool Command::parse(const Strings &argv) {
    Strings extras;
    auto next_position = [&]() -> Field * {
        for (auto &entry : fields)
            if (entry.positional() && (!entry.given() || entry.variadic))
                return &entry;
        return nullptr;
    };
    const auto help=[&]{
        if(!extras.empty())usage_error(109,canonical_command(argument_view(name))+": The following argument was not expected: "+joined(extras,' '));
        return false;
    };
    for (size_t i = 2; i < argv.size(); ++i) {
        const auto &token = argv[i];
        if (token == "--help" || token == "-h")
            return help();
        if (token.size() < 2 || !token.starts_with('-') || (token[1] >= '0' && token[1] <= '9')) {
            if (auto *slot = next_position()) {
                slot->assign(token);
                ++slot->supplied;
            } else
                extras.push_back(token);
            continue;
        }
        const bool long_form = token[1] == '-';
        size_t start = 1;
        while (start < token.size()) {
            auto equal = long_form ? token.find('=') : string::npos;
            auto key = long_form ? token.substr(0, equal) : "-" + token.substr(start, 1);
            auto *opt = find(argument_view(key));
            if (!opt) {
                extras.push_back(token);
                break;
            }
            if (opt->name == "--help")
                return help();
            if (opt->flag()) {
                opt->assign(equal == string::npos ? "true" : token.substr(equal + 1));
                ++opt->supplied;
                if (long_form)
                    break;
                ++start;
                continue;
            }
            ++opt->supplied;
            if (!opt->repeated && opt->supplied > 1)
                usage_error(114, opt->name + ": At most 1 required but received " +
                                     std::to_string(opt->supplied));
            bool attached = long_form ? equal != string::npos : start + 1 < token.size();
            for (int item = 0; item < opt->arity; ++item) {
                if (item == 0 && attached) {
                    opt->assign(token.substr(long_form ? equal + 1 : start + 1));
                } else {
                    // Never swallow another option or let an output-path flag consume --json.
                    // Values which themselves start with "--" use --key=--value.
                    if (i + 1 >= argv.size() || argv[i + 1].starts_with("--") ||
                        (argv[i + 1].starts_with('-') && find(argument_view(argv[i + 1]))))
                        usage_error(114, opt->name + " expects " + std::to_string(opt->arity) +
                                             " value(s)");
                    opt->assign(argv[++i]);
                }
            }
            // Lists can also use space-separated values when all positionals
            // are accounted for. Strict single-token fields keep guest paths
            // and flags separate even with an optional positional argument.
            if (opt->variadic && !next_position())
                while (i + 1 < argv.size() && !argv[i + 1].starts_with('-'))
                    opt->assign(argv[++i]);
            break;
        }
    }
    for (const auto &entry : fields)
        entry.validate();
    if (!extras.empty())
        usage_error(109,
                    canonical_command(argument_view(name)) +
                        (extras.size() == 1 ? ": The following argument was not expected: "
                                            : ": The following arguments were not expected: ") +
                        joined(extras, ' '));
    return true;
}
string Command::usage() const {
    string output = description + "\n\ncx " + name + " [OPTIONS]";
    for (const auto &field : fields)
        if (field.positional())
            output += field.mandatory ? " <" + field.name + ">" : " [" + field.name + "]";
    output += '\n';
    for (bool pos : {true, false}) {
        bool heading = false;
        for (const auto &field : fields) {
            if (pos != field.positional())
                continue;
            if (!heading) {
                output += pos ? "\nPOSITIONALS\n" : "\nOPTIONS\n";
                heading = true;
            }
            string label = field.alias.empty() ? field.name : field.alias + ", " + field.name;
            if (!field.flag())
                label += " " + field.type();
            if (field.arity > 1)
                label += " x " + std::to_string(field.arity);
            if (field.repeated)
                label += " ...";
            if (field.mandatory)
                label += " (required)";
            line(output, label, field.description);
        }
    }
    return output;
}
Command *Catalog::command(const string &name, const string &help_text) {
    if ((!selection.empty() && selection != name) ||
        (!groupSelection.empty() && !group_owns_handler(argument_view(groupSelection),argument_view(name))))
        return &skipped;
    return &commands.emplace_back(name, help_text);
}
Command &Catalog::selected(const string &name) {
    for (auto &command : commands)
        if (command.name == name)
            return command;
    usage_error(106, "unknown command: " + name);
}
string Catalog::usage() const {
    string output = "CX | Build and run modern C++ projects from cx.toml\n\ncx [OPTIONS] "
                    "SUBCOMMAND\n\nOPTIONS\n";
    line(output, "-h, --help", "Show this help, or use cx COMMAND --help");
    line(output, "--version", "Display program version information");
    line(output, "--json", "Request a machine-readable response");
    output += "\nSUBCOMMANDS\n";
    for (auto &c : commands)
        line(output, c.name, c.description);
    return output + "\nTry: cx new aurora   |   cx run --offline    |   cx project plan --json\n";
}
} // namespace cx::cli
