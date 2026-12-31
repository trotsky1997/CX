#include "diagnostic.hpp"
#include "safety.hpp"
#include <algorithm>
#include <climits>

namespace cx {
namespace {
struct Rule {
    const char *code;
    const char *category;
    const char *title;
    const char *reason;
    const char *help;
};

constexpr Rule rules[] = {
    {"CX4001", "syntax", "An expression or declaration is incomplete",
     "The parser reached a token that cannot continue the current construct.",
     "Check the marked token and the end of the previous statement."},
    {"CX4002", "name", "This name is not in scope",
     "Lookup found no visible declaration for this name.",
     "Check the spelling, namespace and declarations available at this point."},
    {"CX4003", "include", "The requested header was not found",
     "The preprocessor could not resolve the include using this target's search paths.",
     "Check the include spelling, the package exporting it and the target's include paths."},
    {"CX4004", "conversion", "The argument has an incompatible type",
     "The supplied expression cannot be converted to the required type here.",
     "Check the receiving declaration and pass the intended value. Avoid an unchecked cast."},
    {"CX4005", "overload", "No overload accepts these arguments",
     "The available declarations do not match this call.",
     "Compare the argument count, types, qualifiers and reference categories with the candidates."},
    {"CX4006", "constraint", "A template requirement is not satisfied",
     "At least one required constraint failed for the selected template arguments.",
     "Change the call to meet the failed requirement or revise the interface if its contract is wrong."},
    {"CX4007", "ownership", "This call needs a copy of a unique owner",
     "The selected overload takes a const reference and tries to construct a new element by copying. A std::unique_ptr cannot be copied.",
     "Move the owner only if this is the intended transfer and there is no later use of the original value. Otherwise keep the owner and pass a suitable borrow or make a distinct object."},
    {"CX4008", "deleted", "This operation is explicitly unavailable",
     "Overload resolution selected a deleted function.",
     "Check why that operation was deleted before changing the argument or the type."},
    {"CX4009", "static_assert", "A compile-time assertion failed",
     "A static assertion rejected this instantiation.",
     "Check the stated precondition at the call site and the assertion in its declaration."},
    {"CX4010", "link", "A referenced symbol has no linked definition",
     "A declaration was visible, but the linker could not find a matching definition.",
     "Check the definition's signature and whether the target includes its object or library."},
    {"CX4011", "link", "More than one object defines this symbol",
     "The linker found conflicting definitions of a symbol.",
     "Keep a single definition or use an inline definition where the language permits it."},
    {"CX4012", "module", "A required module is unavailable",
     "Module lookup did not produce a compatible interface.",
     "Check the module name, the exporting package and the target's compiler options."},
    {"CX4013", "syntax", "A statement needs a terminator",
     "The parser expected a semicolon before the next token.",
     "Check whether the preceding statement should end with a semicolon."},
    {"CX4015", "deleted", "This call requires a deleted copy constructor",
     "The selected overload constructs an element from a constant reference, but copying this type is disabled.",
     "Decide whether to transfer the value, construct it in place or keep an independent object."},
    {"CX4016", "conversion", "The implicit conversion is ambiguous",
     "The compiler reported more than one possible conversion to the requested type.",
     "Review the compiler's candidates and explicitly construct the intended result type. Avoid an unchecked cast."},
    {"CX4014", "member", "This type has no such member",
     "Member lookup did not find the requested name on this type.",
     "Check the receiver's type and the member spelling."},
};

Json describe(const Rule &r) {
    return {{"code", r.code}, {"category", r.category}, {"title", r.title},
            {"explanation", r.reason}, {"suggestions", Json::array({r.help})}};
}
std::string_view view(const string &text) {
    return {text.data(), text.size()};
}
const Rule *lookup(std::string_view code) {
    for (const auto &r : rules)
        if (code == r.code)
            return &r;
    return nullptr;
}
string shorten(const string &s, size_t limit) {
    if (s.size() <= limit)
        return s;
    while (limit && (static_cast<unsigned char>(s[limit]) & 0xc0) == 0x80)
        --limit;
    return s.substr(0, limit) + "...";
}
string quoted_label(const string &s, size_t n = 0) {
    size_t begin = 0;
    while (true) {
        auto pos = s.find('\'', begin);
        if (pos == string::npos)
            return {};
        auto end = s.find('\'', pos + 1);
        if (end == string::npos)
            return {};
        if (!n--)
            return shorten(s.substr(pos + 1, end - pos - 1), 180);
        begin = end + 1;
    }
}
string quotes(string message) {
    // GCC emits English under both C and C.UTF-8, with different quotes.
    for (auto marker : {"\xe2\x80\x98", "\xe2\x80\x99"}) {
        size_t at = 0;
        while ((at = message.find(marker, at)) != string::npos)
            message.replace(at++, 3, "'");
    }
    return message;
}
bool contains(const string &text, std::string_view phrase) {
    return text.find(phrase.data(), 0, phrase.size()) != string::npos;
}
bool has(const Json &row, std::string_view phrase) {
    const auto &message = row.at("message").get_ref<const string &>();
    if (contains(message, phrase))
        return true;
    if (row.contains("related"))
        for (auto &note : row.at("related"))
            if (contains(note.value("message", ""), phrase))
                return true;
    return false;
}

// A failed constraint inside a standard-library header alone is insufficient
// evidence of ownership transfer. Require an instantiation of the copying
// overload and the non-copyable type in the backend result together.
string typed_rule(const Json &row) {
    if (!row.contains("frontendOrdinal"))
        return {};
    if (row.contains("fact")) {
        auto fact = row.at("fact").value("kind", "");
        if (fact == "conversion")
            return "CX4004";
        if (fact == "deleted-copy" || fact == "deleted-function")
            return "CX4008";
    }
    bool constraint = false, invalid = false;
    if (row.contains("related"))
        for (auto &note : row.at("related"))
            if (note.contains("fact") && note.at("fact").value("kind", "") == "constraint") {
                constraint = true;
                invalid |= note.at("fact").value("invalidRequirement", false);
            }
    if (invalid && row.contains("operation")) {
        const auto &op = row.at("operation");
        if (op.value("name", "") == "push_back" && op.value("owner", "").starts_with("std::vector<") &&
            op.value("binding", "") == "const&" && op.contains("deletedCopy")) {
            string owner = op.at("deletedCopy").value("owner", "");
            if (!owner.empty() && op.value("parameterType", "") == "const " + owner)
                return owner.starts_with("std::unique_ptr<") ? "CX4007" : "CX4015";
        }
    }
    return constraint ? "CX4006" : "";
}

string classify(const Json &row, const string &raw) {
    auto s = quotes(row.at("message").get_ref<const string &>());
    if (s.starts_with("#error") || s.starts_with("#warning"))
        return {};
    if (s.starts_with("static assertion failed"))
        return "CX4009";
    if (row.contains("instantiation") && contains(s, "call to 'construct_at'") &&
        has(row, "std::vector<std::unique_ptr<") && has(row, "::push_back' requested here") &&
        has(row, "call to deleted constructor of 'std::unique_ptr<") &&
        has(row, "const std::unique_ptr<"))
        return "CX4007";
    if (contains(s, "unique_ptr<") && contains(s, "construct_at(") &&
        contains(s, "const std::unique_ptr<") && row.contains("instantiation") &&
        contains(raw, "::push_back(const value_type&)") &&
        contains(row.at("instantiation").value("excerpt", ""), "push_back"))
        return "CX4007";
    if (contains(s, "No such file or directory") || contains(s, "file not found")) {
        auto source = row.value("excerpt", "");
        if (contains(source, "#include") || contains(source, "# include"))
            return "CX4003";
    }
    if (contains(s, "has no member named") || contains(s, "no member named") ||
        contains(s, "is not a member of"))
        return "CX4014";
    if (contains(s, "was not declared in this scope") ||
        contains(s, "use of undeclared identifier") || contains(s, "does not name a type") ||
        contains(s, "unknown type name"))
        return "CX4002";
    if (has(row, "constraints not satisfied") || has(row, "constraints not met") ||
        has(row, "constraints were not satisfied") || has(row, "evaluated to 'false'"))
        return "CX4006";
    if (contains(s, "use of deleted function") || contains(s, "call to deleted"))
        return "CX4008";
    if (s.starts_with("conversion from '") && contains(s, " to '") &&
        view(s).ends_with("' is ambiguous"))
        return "CX4016";
    if (contains(s, "invalid conversion from") || contains(s, "cannot convert") ||
        contains(s, "cannot initialize a variable of type") || contains(s, "invalid initialization of reference"))
        return "CX4004";
    if (contains(s, "no matching function") || contains(s, "no matching constructor"))
        return "CX4005";
    if (contains(s, "expected ';'") || contains(s, "expected ',' or ';'"))
        return "CX4013";
    if (s.starts_with("expected ") || s.starts_with("unterminated ") ||
        s.starts_with("unclosed "))
        return "CX4001";
    if (contains(s, "failed to read compiled module") || contains(s, "module file not found"))
        return "CX4012";
    return {};
}

string role(const string &message) {
    if (message.starts_with("value or borrow originates here"))
        return "origin";
    if (message.starts_with("state changed here"))
        return "stateChange";
    if (contains(message, "evaluated to 'false'") || contains(message, "is invalid") ||
        contains(message, "evaluated to false") || contains(message, "does not satisfy"))
        return "failedRequirement";
    if (message.starts_with("candidate ") || message.starts_with("candidate:"))
        return "candidate";
    if (contains(message, "initializing argument") || contains(message, "passing argument") ||
        message.starts_with("declared here"))
        return "declaration";
    if (contains(message, "instantiation of") || contains(message, "required from"))
        return "instantiation";
    return "note";
}

void act_on_call(Json &row) {
    auto it = row.find("instantiation");
    if (it == row.end())
        return;
    Json site = *it;
    row.erase(it);
    Json implementation{{"role", "backend"}, {"message", row.at("message")}};
    for (auto key : {"source", "line", "column", "endLine", "endColumn", "excerpt",
                     "generatedLocation", "locationPrecision"})
        if (row.contains(key)) {
            implementation[key] = row.at(key);
            row.erase(key);
        }
    row["related"].push_back(std::move(implementation));
    row.erase("actions");
    row.update(site);
    row["primaryRole"] = "instantiation";
}

void specialize(Json &row, const string &raw) {
    auto code = row.value("code", "compiler");
    auto severity = row.value("severity", "error");
    if (severity == "fatal error")
        row["severity"] = severity = "error";
    string s = quotes(row.value("message", ""));
    if (code == "compiler" && severity == "error") {
        auto id = typed_rule(row);
        bool typed = !id.empty();
        if (!typed)
            id = classify(row, raw);
        if (!id.empty()) {
            row.update(describe(*lookup(view(id))));
            row["classification"] = typed ? "frontend" : "backend-pattern";
            code = id;
        }
    }
    act_on_call(row);
    auto name = quoted_label(s);
    if (code == "CX4005" && row.contains("related")) {
        Json *only = nullptr;
        for (auto &candidate : row.at("related"))
            if (candidate.value("role", "") == "candidate") {
                if (only) {
                    only = nullptr;
                    break;
                }
                only = &candidate;
            }
        if (only) {
            auto conversion = quotes(only->value("message", ""));
            if (conversion.starts_with("candidate function not viable: no known conversion from '")) {
                auto actual = quoted_label(conversion);
                auto expected = quoted_label(conversion, 1);
                if (!actual.empty() && !expected.empty()) {
                    code = "CX4004";
                    row.update(describe(*lookup(view(code))));
                    row["actual"] = actual;
                    row["expected"] = expected;
                    row["title"] = "Expected '" + expected + "', got '" + actual + "'";
                    (*only)["role"] = "declaration";
                }
            }
        }
    }
    if (code == "CX4003") {
        auto file = trim(s.substr(0, s.rfind(": ")));
        if (contains(s, "file not found"))
            file = name;
        if (!file.empty()) {
            row["header"] = file;
            row["title"] = "Cannot find header '" + shorten(file, 128) + "'";
        }
    }
    if (code == "CX4002" && !name.empty()) {
        row["name"] = name;
        row["title"] = "Cannot find '" + name + "' in this scope";
    }
    if (code == "CX4004" && (s.starts_with("invalid conversion from '") ||
                              s.starts_with("cannot convert '"))) {
        string required = quoted_label(s, 1);
        if (!name.empty() && !required.empty()) {
            row["expected"] = required;
            row["actual"] = name;
            row["title"] = "Expected '" + required + "', got '" + name + "'";
        }
    }
    if (code == "CX4004" && row.contains("fact") && row.at("fact").value("kind", "") == "conversion") {
        const auto &f = row.at("fact");
        row["expected"] = f.at("expectedType");
        row["actual"] = f.at("actualType");
        auto expected = f.at("expectedType").get<string>(), actual = f.at("actualType").get<string>();
        row["title"] = "Expected '" + expected + "', got '" + actual + "'";
        if (f.contains("signature"))
            row["explanation"] = "Required by " + f.at("signature").get<string>() + ".";
    }
    if (code == "CX4006" && row.contains("related")) {
        for (const auto &note : row.at("related"))
            if (note.value("role", "") == "failedRequirement") {
                row["failedRequirement"] = note.value("message", "");
                break;
            }
    }
    if (code == "CX4006" && row.contains("related"))
        for (const auto &note : row.at("related")) {
            if (!note.contains("fact") || note.at("fact").value("kind", "") != "constraint")
                continue;
            const auto &f = note.at("fact");
            row["requirement"] = f;
            auto expression = f.at("expression").get<string>();
            row["failedRequirement"] = expression +
                (f.value("invalidRequirement", false) ? " is ill-formed." : " evaluated to false.");
            if (f.contains("name") && f.contains("types") && !f.at("types").empty()) {
                auto name = f.at("name").get<string>();
                auto type = f.at("types").front().get<string>();
                row["title"] = "A requirement of '" + name + "' failed for '" + type + "'";
                if (f.contains("concepts") && f.at("concepts").size() == 1) {
                    const auto &c = f.at("concepts").front();
                    auto requirement = c.at("expression").get<string>();
                    row["failedRequirement"] = "'" + name + "' requires " + requirement +
                                                ". The constraint failed for '" + type + "'.";
                    if (requirement == "integral<T>" && c.contains("declaration") &&
                        c.at("declaration").value("system", false) &&
                        path(c.at("declaration").value("source", "")).filename() == "concepts" &&
                        c.at("name") == "integral" && expression.starts_with("is_integral_v<") &&
                        f.value("evaluatedTo", true) == false) {
                        row["title"] = "'" + name + "' requires an integer type, got '" + type + "'";
                        row["expected"] = "std::integral";
                        row["actual"] = type;
                        row["failedRequirement"] = "The parameter is constrained by std::integral.";
                        row["suggestions"] = Json::array({
                            "Pass an integer if whole values are intended. If fractional values are valid, check the function's constraint."});
                    }
                    if (f.contains("declaration") && !f.at("declaration").value("system", false)) {
                        auto declared = f.at("declaration");
                        declared["role"] = "declaration";
                        declared["message"] = requirement;
                        row["related"].push_back(std::move(declared));
                    }
                }
            }
            break;
        }
    if (code == "CX4007") {
        row["title"] = "push_back would copy a std::unique_ptr";
        row["expected"] = "copy-constructible element";
        row["actual"] = "std::unique_ptr";
        row["actions"] = Json::array({{{"title", "Transfer ownership to the container"},
                                        {"applicability", "review"},
                                        {"requires", {"ownership transfer is intended",
                                                      "the original value is no longer needed"}}}});
    }
    if ((code == "CX4007" || code == "CX4015") && row.contains("operation") &&
        row.at("operation").contains("deletedCopy")) {
        const auto &op = row.at("operation");
        row["actual"] = op.at("deletedCopy").at("owner");
        row["expected"] = "copy-constructible element";
        if (code == "CX4015")
            row["title"] = "push_back requires a copy of '" + row.at("actual").get<string>() + "'";
        if (op.contains("argument") && op.at("argument").value("const", false)) {
            row.erase("actions");
            row["suggestions"] = Json::array({"This argument is const. Moving a const value cannot transfer it to a non-const rvalue reference. Check the ownership contract."});
        }
    }
    if (code == "CX4013") {
        if (contains(s, "at end of")) {
            row["title"] = "Expected ';' at the end of the statement";
            row["primaryRole"] = "insertion";
            row["suggestions"] = Json::array({"Check whether the marked statement should end with ';'."});
        } else {
            row["title"] = "Expected ';' before the next token";
            row["primaryRole"] = "detectedAt";
        }
    }
    if (code == "CX2001" && (contains(s, "same call") || contains(s, "mutable call argument"))) {
        row["title"] = "Two arguments borrow the same object, one for writing";
        row["explanation"] = "Both references remain live until the call returns.";
        row["suggestions"] = Json::array({"Use distinct storage for the arguments, or compute the updates in separate calls."});
    }
    if (code.starts_with("CX") && s.compare(0, code.size() + 3, "[" + code + "] ") == 0)
        s.erase(0, code.size() + 3);
    if (!row.contains("title"))
        row["title"] = shorten(s, 196);
    if (!row.contains("category"))
        row["category"] = code.starts_with("-W") ? "warning" : "compiler";
    if (row.contains("source")) {
        if (!row.contains("primaryRole"))
            row["primaryRole"] = "use";
        if (!row.contains("columnUnit"))
            row["columnUnit"] = row.value("provenance", "") == "sarif"
                                    ? "display" : "backend";
    }
    row["message"] = shorten(row.at("message").get<string>(), 1024);
}

// The complete field must be a positive decimal int. An invalid location
// never suppresses the symbol diagnostic.
int linker_line(const string &text, size_t begin, size_t end) {
    int number = 0;
    for (size_t i = begin; i < end; ++i) {
        const int digit = text[i] - '0';
        if (digit < 0 || digit > 9 || number > (INT_MAX - digit) / 10)
            return 0;
        number = number * 10 + digit;
    }
    return number;
}

// The linker has a separate grammar from a compiler diagnostic. Match
// only records from an actual link invocation. Include unresolved symbols
// individually, ignoring the trailing collect2/driver summary.
Json link_messages(const string &raw) {
    Json out = Json::array();
    struct Pattern { const char *marker, *id; };
    static constexpr Pattern patterns[] = {
        {"undefined reference to ", "CX4010"}, {"undefined symbol: ", "CX4010"},
        {"multiple definition of ", "CX4011"}, {"duplicate symbol: ", "CX4011"}};
    size_t next = 0;
    while (next < raw.size() && out.size() < 128) {
        const auto start = next;
        const auto lf = raw.find('\n', start);
        const auto end = lf == string::npos ? raw.size() : lf;
        next = lf == string::npos ? end : lf + 1;
        if (end - start > 16384)
            continue;
        const auto line = raw.substr(start, end - start);
        for (auto [tag, code] : patterns) {
            auto at = line.find(tag);
            if (at == string::npos)
                continue;
            auto symbol = trim(line.substr(at + std::char_traits<char>::length(tag)));
            if (symbol.starts_with('`') || symbol.starts_with('\'')) {
                auto quote = symbol.rfind('\'');
                if (quote != string::npos && quote > 1)
                    symbol = symbol.substr(1, quote - 1);
            }
            if (symbol.empty())
                continue;
            symbol = shorten(symbol, 300);
            auto r = describe(*lookup(code));
            r["title"] = string(code[5] == '0' ? "No linked definition for " :
                                                        "Conflicting definitions for ") + symbol;
            r["severity"] = "error";
            r["symbol"] = symbol;
            r["message"] = shorten(line, 1024);
            r["stage"] = "link";
            r["provenance"] = "linker-text";
            r["classification"] = "backend-pattern";
            auto before = trim(line.substr(0, at));
            // GNU ld, debug info present: filename:line:(.section+offset):
            auto offset = before.rfind(":(");
            if (offset != string::npos) {
                auto file_end = before.rfind(':', offset - 1);
                if (file_end != string::npos && file_end && file_end + 1 < offset) {
                    if (const int number = linker_line(before, file_end + 1, offset)) {
                        auto name = before.substr(0, file_end);
                        if (auto prefix = name.rfind(": "); prefix != string::npos)
                            name.erase(0, prefix + 2);
                        if (!name.empty()) {
                            r["source"] = name;
                            r["line"] = number;
                            r["locationPrecision"] = "line";
                            r["primaryRole"] = code[5] == '0' ? "reference" : "definition";
                        }
                    }
                }
            }
            out.push_back(std::move(r));
            break;
        }
    }
    return out;
}
} // namespace

Json diagnostic_help(const string &code) {
    if (auto rule = lookup(view(code)))
        return describe(*rule);
    return nullptr;
}

Json diagnostic_rows(const string &kind, const string &raw, Json rows) {
    if (kind == "config_pattern" && rows.is_array())
        return rows;
    if (!rows.is_array()) {
        if (raw.size() > 4 * 1024 * 1024)
            return Json::array();
        if (kind == "compiler" && raw.starts_with("linking ")) {
            auto links = link_messages(raw);
            if (!links.empty())
                return links;
        }
        rows = compiler_messages(raw);
    }
    if (rows.empty())
        return Json::array();
    Json roots = Json::array();
    for (auto &row : rows) {
        if (!row.is_object() || !row.contains("message") || !row.at("message").is_string())
            continue;
        auto level = row.value("severity", "");
        if (level == "note" && !roots.empty()) {
            Json &root = roots.back();
            auto &notes = root["related"];
            auto value = row.at("message").get<string>();
            row["role"] = role(quotes(value));
            row["message"] = shorten(value, 512);
            if (notes.size() < 12 || row.at("role") == "failedRequirement")
                notes.push_back(std::move(row));
            else
                root["omittedNotes"] = root.value("omittedNotes", 0) + 1;
        } else {
            if (kind == "cppfront" && row.value("code", "") == "compiler")
                row["code"] = "cppfront";
            row["stage"] = kind == "cppfront" ? "cpp2" : "compile";
            roots.push_back(std::move(row));
        }
    }
    for (auto &r : roots)
        specialize(r, raw);
    return roots;
}

bool user_diagnostic(const string &kind, const Json &rows) {
    if ((kind != "compiler" && kind != "cppfront" && kind != "precompile" && kind != "config_pattern") ||
        !rows.is_array() || rows.empty())
        return false;
    return std::any_of(rows.begin(), rows.end(), [](const Json &row) {
        return row.value("severity", "") == "error" && row.contains("title");
    });
}
string diagnostic_summary(const Json &rows) {
    auto i = std::find_if(rows.begin(), rows.end(), [](const auto &row) {
        return row.value("severity", "") == "error";
    });
    if (i == rows.end())
        i = rows.begin();
    return i == rows.end() ? string() : i->value("code", "compiler") + " " + i->value("title", "");
}
} // namespace cx
