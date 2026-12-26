// SPDX-License-Identifier: Apache-2.0
#include "arguments.hpp"
#include "cli_paths.hpp"
#include <algorithm>
#include <charconv>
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
template <class T> bool number(std::string_view input, T &result) {
    if (input.empty())
        return false;
    if (input.front() == '+') {
        input.remove_prefix(1);
        if (input.empty() || input.front() == '-')
            return false;
    }
    auto [end, ec] = std::from_chars(input.data(), input.data() + input.size(), result);
    if (ec != std::errc{} || end != input.data() + input.size())
        return false;
    if constexpr (std::is_floating_point_v<T>)
        return std::isfinite(result);
    return true;
}
[[noreturn]] void usage_error(int code, string message) { throw Invalid{code, std::move(message)}; }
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
bool boolean_value(std::string_view text, bool &value) {
    if (text == "true" || text == "1" || text == "on" || text == "yes")
        value = true;
    else if (text == "false" || text == "0" || text == "off" || text == "no")
        value = false;
    else
        return false;
    return true;
}
Field::Field(string names, Destination target, string help_text)
    : destination(target), description(std::move(help_text)) {
    auto pos = names.find(',');
    if (pos != string::npos) {
        alias = names.substr(0, pos);
        names.erase(0, pos + 1);
    }
    name = std::move(names);
    if (name.empty() || (!alias.empty() && (alias.size() != 2 || alias.front() != '-')))
        throw std::logic_error("invalid CLI declaration");
    if (std::holds_alternative<bool *>(target) || std::holds_alternative<std::monostate>(target))
        arity = 0;
}
string Field::type() const {
    if (flag())
        return "flag";
    string base = std::holds_alternative<int *>(destination)             ? "INT"
                  : (std::holds_alternative<unsigned int *>(destination) ||
                     std::holds_alternative<std::uint64_t *>(destination)) ? "UINT"
                  : std::holds_alternative<double *>(destination)        ? "FLOAT"
                                                                         : "TEXT";
    switch (rule) {
    case Check::choices:
        return base + ":{" + joined(allowed, ',') + "}";
    case Check::range:
        return base + ":INT in " + interval(low, high);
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
    if (auto p = std::get_if<bool *>(&destination)) {
        if (!boolean_value(v, **p))
            usage_error(104, name + " expects true or false");
    } else if (auto p = std::get_if<string *>(&destination)) {
        **p = v;
    } else if (auto p = std::get_if<Path *>(&destination)) {
        **p = cx::path(v);
    } else if (auto p = std::get_if<Strings *>(&destination)) {
        if (!separator)
            (*p)->push_back(v);
        else {
            size_t first = 0;
            for (;;) {
                auto last = v.find(separator, first);
                auto item = v.substr(first, last - first);
                if (item.empty())
                    usage_error(105, name + " contains an empty value");
                (*p)->push_back(std::move(item));
                if (last == string::npos)
                    break;
                first = last + 1;
            }
        }
    } else if (auto p = std::get_if<int *>(&destination)) {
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
        **p = x;
    } else if (auto p = std::get_if<unsigned int *>(&destination)) {
        unsigned int x = 0;
        if (!number(v, x) || (x == 0 && rule == Check::positive) ||
            (rule == Check::range && (static_cast<std::int64_t>(x) < low || static_cast<std::int64_t>(x) > high)))
            usage_error(105, name + " expects " + type());
        **p = x;
    } else if (auto p = std::get_if<std::uint64_t *>(&destination)) {
        std::uint64_t x = 0;
        if (!number(v, x) || (x == 0 && rule == Check::positive))
            usage_error(105, name + " expects " + type());
        **p = x;
    } else if (auto p = std::get_if<double *>(&destination)) {
        double x = 0;
        if (!number(v, x) || (rule == Check::nonnegative && x < 0))
            usage_error(105, name + " expects " + type());
        **p = x;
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
        fields.emplace_back("-h,--help", std::monostate{}, "Print this help message and exit");
}
Field *Command::find(std::string_view key) {
    for (auto &item : fields)
        if (item.matches(key))
            return &item;
    return nullptr;
}
Field *Command::value(const string &key, Field::Destination dst, const string &text) {
    if (name.empty())
        return &ignored;
    return &fields.emplace_back(key, dst, text);
}
Field *Command::flag(const string &key, bool &out, const string &text) {
    return value(key, &out, text);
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
        if(!extras.empty())usage_error(109,canonical_command(name)+": The following argument was not expected: "+joined(extras,' '));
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
            auto *opt = find(key);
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
                        (argv[i + 1].starts_with('-') && find(argv[i + 1])))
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
                    canonical_command(name) +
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
        (!groupSelection.empty() && !group_owns_handler(groupSelection,name)))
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
