// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include "migration_json.hpp"
#include <cctype>
#include <charconv>
#include <cstdint>
#include <limits>
#include <utility>

namespace cx::migration::cmake {
namespace {
using Number = std::int64_t;
struct Math {
    const string &s;
    const Location &at;
    size_t pos = 0;
    void skip() {
        while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos])))
            ++pos;
    }
    [[noreturn]] void bad() const {
        at.error("invalid or overflowing math(EXPR) expression", "math");
    }
    Number parse(int min = 0, int depth = 0) {
        if (depth > 64)
            at.error("expression nesting limit", "limit");
        skip();
        if (pos == s.size())
            bad();
        Number left = 0;
        if (s[pos] == '(') {
            ++pos;
            left = parse(0, depth + 1);
            skip();
            if (pos == s.size() || s[pos++] != ')')
                bad();
        } else if (s[pos] == '~' || s[pos] == '-' || s[pos] == '+') {
            char c = s[pos++];
            left = parse(7, depth + 1);
            if (c == '~')
                left = ~left;
            if (c == '-') {
                if (left == std::numeric_limits<Number>::min())
                    bad();
                left = -left;
            }
        } else {
            bool hex = s.compare(pos, 2, "0x") == 0 || s.compare(pos, 2, "0X") == 0;
            if (hex)
                pos += 2;
            const auto [p, ec] =
                std::from_chars(s.data() + pos, s.data() + s.size(), left, hex ? 16 : 10);
            if (ec != std::errc{})
                bad();
            pos = static_cast<size_t>(p - s.data());
        }
        static const std::map<char, int> ops = {{'|', 1}, {'^', 2}, {'&', 3}, {'<', 4}, {'>', 4},
                                                {'+', 5}, {'-', 5}, {'*', 6}, {'/', 6}, {'%', 6}};
        constexpr auto low = std::numeric_limits<Number>::min(),
                       high = std::numeric_limits<Number>::max();
        while (true) {
            skip();
            if (pos == s.size() || s[pos] == ')')
                break;
            auto op = s[pos];
            if (!ops.contains(op))
                bad();
            int precedence = ops.at(op);
            if (precedence < min)
                break;
            ++pos;
            if ((op == '<' || op == '>') && (pos == s.size() || s[pos++] != op))
                bad();
            Number rhs = parse(precedence + 1, depth + 1);
            switch (op) {
            case '+':
                if ((rhs > 0 && left > high - rhs) || (rhs < 0 && left < low - rhs))
                    bad();
                left += rhs;
                break;
            case '-':
                if ((rhs < 0 && left > high + rhs) || (rhs > 0 && left < low + rhs))
                    bad();
                left -= rhs;
                break;
            case '*':
                if (left > 0   ? (rhs > high / left || rhs < low / left)
                    : left < 0 ? (rhs > 0 ? left < low / rhs : rhs < high / left)
                               : false)
                    bad();
                left *= rhs;
                break;
            case '/':
            case '%':
                if (rhs == 0 || (left == low && rhs == -1))
                    bad();
                left = op == '/' ? left / rhs : left % rhs;
                break;
            case '&':
                left &= rhs;
                break;
            case '|':
                left |= rhs;
                break;
            case '^':
                left ^= rhs;
                break;
            case '<':
            case '>':
                if (rhs < 0 || rhs > 63)
                    bad();
                left = op == '<' ? left << rhs : left >> rhs;
                break;
            default:
                bad();
            }
        }
        return left;
    }
};
void parse_arguments(Scope &sc, Strings a, const Location &at) {
    size_t start = 0;
    const bool parse_argv = !a.empty() && a.front() == "PARSE_ARGV";
    if (parse_argv) {
        if (a.size() != 6 || !sc.vars.contains("ARGC"))
            at.error("cmake_parse_arguments(PARSE_ARGV) requires six arguments and function ARGC", "syntax");
        int b = number(a[1], at, 0, 250000), end = number(sc.value("ARGC"), at, 0, 250000);
        start = 2;
        for (int i = b; i < end; ++i) {
            auto key = "ARGV" + std::to_string(i);
            if (!sc.vars.contains(key))
                at.error("cmake_parse_arguments(PARSE_ARGV) missing " + key, "syntax");
            a.push_back(sc.value(key));
        }
    } else {
        expect(a, 4, at, "cmake_parse_arguments");
        // The ordinary signature deliberately flattens lists; PARSE_ARGV
        // instead consumes each supplied argument as a separate value.
        Strings flattened(a.begin(), a.begin() + 4);
        for (size_t i = 4; i < a.size(); ++i)
            extend(flattened, list(a[i]));
        a = std::move(flattened);
    }
    expect(a, start + 4, at, "cmake_parse_arguments");
    auto prefix = a[start] + "_";
    std::map<string, int> roles;
    for (int i = 0; i < 3; ++i)
        for (auto &name : list(a[start + 1 + i])) {
            if (!roles.emplace(name, i).second)
                at.error("duplicate keyword " + name, "syntax");
            if (!i)
                sc.put(prefix + name, "FALSE");
            else
                sc.vars.erase(prefix + name);
        }
    Variables values;
    Strings missing;
    string name;
    for (size_t i = start + 4; i < a.size(); ++i) {
        auto &value = a[i];
        if (roles.contains(value)) {
            if (!name.empty() && !values.contains(name))
                unique_add(missing, name);
            name = value;
            int role = roles.at(name);
            if (role == 0) {
                sc.put(prefix + name, "TRUE");
                name.clear();
            } else if (role == 1)
                values.erase(name);
            continue;
        }
        auto key = name.empty() ? "UNPARSED_ARGUMENTS" : name;
        if (values.contains(key))
            values[key] += ';';
        if (parse_argv && (name.empty() || roles.at(name) == 2)) {
            // List-valued outputs must preserve semicolons inside one ARGV#
            // as part of that element, unlike one-value keyword strings.
            for (char ch : value) {
                if (ch == ';')
                    values[key] += '\\';
                values[key] += ch;
            }
        } else
            values[key] += value;
        if (!name.empty() && roles.at(name) == 1)
            name.clear();
    }
    if (!name.empty() && !values.contains(name))
        unique_add(missing, name);
    sc.vars.erase(prefix + "UNPARSED_ARGUMENTS");
    sc.vars.erase(prefix + "KEYWORDS_MISSING_VALUES");
    if (!missing.empty())
        sc.put(prefix + "KEYWORDS_MISSING_VALUES", join(missing, ";"));
    for (auto &[k, v] : values)
        sc.put(prefix + k, v);
}
} // namespace
void string_join(Scope &sc, const Strings &args, const Location &at, Context &ctx) {
    if (args.size() < 3 || args[0] != "JOIN")
        at.error("string(JOIN) requires glue and output variable", "syntax");
    constexpr size_t max_output = 8 * 1024 * 1024;
    size_t size = 0;
    const auto account = [&](size_t n) {
        if (n > max_output - size)
            at.error("string(JOIN) exceeds static variable size limit", "limit");
        size += n;
    };
    for (size_t i = 3; i < args.size(); ++i) {
        if (i > 3) account(args[1].size());
        account(args[i].size());
    }
    ctx.tick(at, 1 + size / 64 + args.size());
    string output;
    output.reserve(size);
    for (size_t i = 3; i < args.size(); ++i) {
        if (i > 3) output += args[1];
        output += args[i];
    }
    sc.put(args[2], output);
}
void string_find(Scope &sc, const Strings &args, const Location &at) {
    if ((args.size() != 4 && args.size() != 5) || args[0] != "FIND")
        at.error("string(FIND) requires input, substring, output and optional REVERSE", "syntax");
    if (args.size() == 5 && args[4] != "REVERSE")
        at.error("string(FIND) only supports REVERSE as the final flag", "syntax");
    if (args[3] == "REVERSE")
        at.error("string(FIND) requires an output variable before REVERSE", "syntax");
    const auto offset = args.size() == 5 ? args[1].rfind(args[2]) : args[1].find(args[2]);
    sc.put(args[3], offset == string::npos ? "-1" : std::to_string(offset));
}
void string_regex_quote(Scope &sc,const Strings &args,const Location &at,Context &ctx){
    if(args.size()<4||args[0]!="REGEX"||args[1]!="QUOTE"||args[2].empty())
        at.error("string(REGEX QUOTE) requires output variable and input","syntax");
    constexpr std::string_view metacharacters=R"([]()+*^.$?|\)";
    constexpr size_t limit=8*1024*1024;
    string result;
    for(size_t i=3;i<args.size();++i){
        ctx.tick(at,1+args[i].size()/64);
        for(char byte:args[i]){
            if(byte=='\0')at.error("NUL in string(REGEX QUOTE) input","syntax");
            const bool escape=metacharacters.find(byte)!=std::string_view::npos;
            if((escape?2u:1u)>limit-result.size())
                at.error("string(REGEX QUOTE) exceeds static variable size limit","limit");
            if(escape)result.push_back('\\');
            result.push_back(byte);
        }
    }
    sc.put(args[2],result);
}
void string_ascii(Scope &sc,const Strings &args,const Location &at,Context &ctx){
    if(args.size()<3||args[0]!="ASCII"||args.back().empty())
        at.error("string(ASCII) requires decimal numbers and an output variable","syntax");
    const size_t count=args.size()-2;
    if(count>8*1024*1024)
        at.error("string(ASCII) exceeds static variable size limit","limit");
    string result;
    result.reserve(count);
    for(size_t i=1;i+1<args.size();++i){
        const auto& text=args[i];
        ctx.tick(at,1+text.size()/64);
        int value=0;
        const auto [end,ec]=std::from_chars(text.data(),text.data()+text.size(),value,10);
        if(ec!=std::errc{}||end!=text.data()+text.size()||value<1)
            at.error("string(ASCII) requires a positive decimal byte code","value");
        // Static text variables cannot carry a binary NUL, and raw high
        // bytes are not necessarily valid UTF-8. Preserve ASCII exactly.
        if(value>127)
            at.error("string(ASCII) supports ASCII byte codes 1 through 127");
        result.push_back(static_cast<char>(value));
    }
    sc.put(args.back(),result);
}
void string_hex(Scope &sc, const Strings &args, const Location &at, Context &ctx) {
    if (args.size() != 3 || args[0] != "HEX")
        at.error("string(HEX) requires input and output variable", "syntax");
    const auto& input = args[1];
    constexpr size_t max_output = 8 * 1024 * 1024; // Existing scope value limit.
    if (input.size() > max_output / 2)
        at.error("string(HEX) exceeds static variable size limit", "limit");
    ctx.tick(at, 1 + input.size() / 32);
    constexpr char digits[] = "0123456789abcdef";
    string output;
    output.reserve(input.size() * 2);
    for (const unsigned char byte : input) {
        output += digits[byte >> 4];
        output += digits[byte & 15];
    }
    sc.put(args[2], output);
}
void string_make_c_identifier(Scope &sc, const Strings &args, const Location &at) {
    if (args.size() != 3 || args[0] != "MAKE_C_IDENTIFIER")
        at.error("string(MAKE_C_IDENTIFIER) requires input and output variable", "syntax");
    string output;
    const auto& text = args[1];
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    if (!text.empty() && digit(text.front())) output += '_';
    for (const auto c : text) {
        const bool allowed = digit(c) || (c >= 'a' && c <= 'z') ||
                             (c >= 'A' && c <= 'Z') || c == '_';
        output += allowed ? c : '_';
    }
    sc.put(args[2], output);
}
void string_repeat(Scope &sc, const Strings &args, const Location &at, Context &ctx) {
    if (args.size() != 4 || args[0] != "REPEAT")
        at.error("string(REPEAT) requires input, count and output variable", "syntax");
    const auto count = static_cast<size_t>(number(args[2], at, 0, std::numeric_limits<int>::max()));
    const auto& value = args[1];
    constexpr size_t max_output = 8 * 1024 * 1024; // Existing scope value limit.
    if (count && value.size() > max_output / count)
        at.error("string(REPEAT) exceeds static variable size limit", "limit");
    const auto size = value.size() * count;
    ctx.tick(at, 1 + size / 64);
    string output;
    if (size) {
        output.reserve(size);
        for (size_t i = 0; i < count; ++i) output += value;
    }
    sc.put(args[3], output);
}
void string_compare(Scope &sc, const Strings &args, const Location &at) {
    if (args.size() != 5 || args[0] != "COMPARE")
        at.error("string(COMPARE) requires mode, two strings and output variable", "syntax");
    const auto& mode = args[1];
    const int order = args[2].compare(args[3]);
    bool result;
    if (mode == "EQUAL") result = order == 0;
    else if (mode == "NOTEQUAL") result = order != 0;
    else if (mode == "LESS") result = order < 0;
    else if (mode == "GREATER") result = order > 0;
    else if (mode == "LESS_EQUAL") result = order <= 0;
    else if (mode == "GREATER_EQUAL") result = order >= 0;
    else at.error("unsupported string(COMPARE) mode " + mode, "syntax");
    sc.put(args[4], result ? "1" : "0");
}
void math_expression(Scope &sc, const Strings &args, const Location &at) {
    if ((args.size() != 3 && args.size() != 5) || args[0] != "EXPR")
        at.error("math requires EXPR result expression and optional OUTPUT_FORMAT", "syntax");
    bool hex = false;
    if (args.size() == 5) {
        if (args[3] != "OUTPUT_FORMAT" || (args[4] != "DECIMAL" && args[4] != "HEXADECIMAL"))
            at.error("math(EXPR) requires OUTPUT_FORMAT DECIMAL or HEXADECIMAL", "syntax");
        hex = args[4] == "HEXADECIMAL";
    }
    Math calc{args[2], at};
    const auto result = calc.parse();
    if (calc.pos != args[2].size())
        calc.bad();
    if (hex) {
        char digits[16];
        const auto end = std::to_chars(digits, digits + sizeof(digits),
                                       static_cast<std::uint64_t>(result), 16).ptr;
        sc.put(args[1], "0x" + string(digits, end));
    } else
        sc.put(args[1], std::to_string(result));
}
namespace {
bool cmake_json_equal(const Json &left, const Json &right, const Location &at, Context &ctx) {
    ctx.tick(at);
    // JsonCpp compares integer and real types distinctly. nlohmann's
    // parser stores nonnegative integers unsigned, including small values,
    // so compare signed/unsigned integers by exact mathematical value.
    if (left.is_number_integer() && right.is_number_integer()) {
        if (left.is_number_unsigned() && right.is_number_unsigned())
            return left.get<std::uint64_t>() == right.get<std::uint64_t>();
        if (!left.is_number_unsigned() && !right.is_number_unsigned())
            return left.get<std::int64_t>() == right.get<std::int64_t>();
        const auto &signed_value = left.is_number_unsigned() ? right : left;
        const auto &unsigned_value = left.is_number_unsigned() ? left : right;
        const auto value = signed_value.get<std::int64_t>();
        return value >= 0 && static_cast<std::uint64_t>(value) == unsigned_value.get<std::uint64_t>();
    }
    if (left.type() != right.type()) return false;
    if (left.is_array()) {
        if (left.size() != right.size()) return false;
        for (size_t i = 0; i < left.size(); ++i)
            if (!cmake_json_equal(left.at(i), right.at(i), at, ctx)) return false;
        return true;
    }
    if (left.is_object()) {
        if (left.size() != right.size()) return false;
        for (const auto &[key, item] : left.items()) {
            if (!right.contains(key) || !cmake_json_equal(item, right.at(key), at, ctx))
                return false;
        }
        return true;
    }
    return left == right;
}
}
void string_json_read(Scope &sc, const Strings &args, const Location &at, Context &ctx) {
    if (args.size() < 4 || args[1].empty())
        at.error("string(JSON) requires output variable, mode and JSON input", "syntax");
    string error_variable;
    size_t position = 2;
    if (args[position] == "ERROR_VARIABLE") {
        if (args.size() < 6 || args[position + 1].empty())
            at.error("string(JSON) requires error variable, mode and input", "syntax");
        error_variable = args[position + 1];
        position += 2;
    }
    const auto &mode = args[position++];
    const bool mutate = mode == "SET" || mode == "REMOVE";
    if (mode != "GET" && mode != "TYPE" && mode != "LENGTH" && mode != "MEMBER" &&
        mode != "EQUAL" && !mutate)
        at.error("unsupported string(JSON) mode " + mode);
    if (mode == "EQUAL" && args.size() != position + 2)
        at.error("string(JSON EQUAL) requires two JSON inputs", "syntax");
    const size_t trailing = mode == "SET" ? 2 : mode == "MEMBER" || mode == "REMOVE" ? 1 : 0;
    if (args.size() < position + 1 + trailing)
        at.error("string(JSON) requires input and mode-specific arguments", "syntax");
    const auto &input = args[position++];
    const auto path_begin = position;
    size_t path_end = args.size() - trailing;
    auto error = [&](const string &reason, size_t progress) {
        if (error_variable.empty())
            at.error(reason, "json");
        string missing;
        for (size_t i = path_begin; i < progress; ++i) {
            missing += args[i];
            missing += '-';
        }
        sc.put(args[1], missing + "NOTFOUND");
        sc.put(error_variable, reason);
    };
    if (input.size() > 1024 * 1024 || args.size() - path_begin > 128)
        at.error("string(JSON) exceeds static input or path limit", "limit");
    ctx.tick(at, 1 + input.size() / 64 + args.size() - path_begin);
    auto parse_input = [&](const string &bytes) -> std::optional<Json> {
        if (bytes.size() > 1024 * 1024)
            at.error("string(JSON) exceeds static input limit", "limit");
        ctx.tick(at, 1 + bytes.size() / 64);
        auto first = bytes.find_first_not_of(" \t\r\n");
        const auto kind = first != string::npos && bytes[first] == '{' ? JsonRoot::object
                        : first != string::npos && bytes[first] == '[' ? JsonRoot::array
                                                                      : JsonRoot::scalar;
        try {
            return parse_migration_json(bytes, {kind, 100000, 40, 200000});
        } catch (JsonIssue issue) {
            if (issue == JsonIssue::limit || issue == JsonIssue::root)
                at.error("string(JSON) exceeds static JSON limits or root shape", "limit");
            if (issue == JsonIssue::duplicate)
                at.error("string(JSON) duplicate object member", "json");
            error("string(JSON) invalid JSON input", path_begin);
            return std::nullopt;
        }
    };
    auto doc = parse_input(input);
    if (!doc) return;
    if (mode == "EQUAL") {
        auto other = parse_input(args.back());
        if (!other) return;
        const bool equal = cmake_json_equal(*doc, *other, at, ctx);
        if (!error_variable.empty()) sc.put(error_variable, "NOTFOUND");
        sc.put(args[1], equal ? "ON" : "OFF");
        return;
    }
    Json *value = &*doc;
    auto index = [](const string &text, size_t bound, size_t &out) {
        if (text.empty()) return false;
        auto result = std::from_chars(text.data(), text.data() + text.size(), out);
        return result.ec == std::errc{} && result.ptr == text.data() + text.size() &&
               out < bound;
    };
    for (; position < path_end; ++position) {
        const auto &part = args[position];
        if (value->is_object() && value->contains(part))
            value = &value->at(part);
        else if (value->is_array()) {
            size_t item = 0;
            if (!index(part, value->size(), item)) {
                error("string(JSON) array index is invalid or out of range", position + 1);
                return;
            }
            value = &value->at(item);
        } else {
            error("string(JSON) member missing or path traverses a scalar", position + 1);
            return;
        }
    }
    string result;
    if (mutate) {
        const auto &member = args[path_end];
        if (mode == "REMOVE") {
            if (value->is_object()) value->erase(member);
            else if (value->is_array()) {
                size_t item = 0;
                if (!index(member, value->size(), item)) {
                    error("string(JSON REMOVE) array index is invalid or out of range", path_end + 1);
                    return;
                }
                value->erase(item);
            } else {
                error("string(JSON REMOVE) requires an object or array", path_end);
                return;
            }
        } else {
            auto added = parse_input(args.back());
            if (!added) return;
            if (value->is_object()) (*value)[member] = std::move(*added);
            else if (value->is_array()) {
                size_t item = 0;
                if (!index(member, std::numeric_limits<unsigned int>::max(), item)) {
                    error("string(JSON SET) array index is invalid", path_end + 1);
                    return;
                }
                if (item < value->size()) (*value)[item] = std::move(*added);
                else value->push_back(std::move(*added));
            } else {
                error("string(JSON SET) requires an object or array", path_begin);
                return;
            }
        }
        // Both inputs were separately bounded. Composing them can exceed
        // the same nesting/event/byte limit, so enforce it on the result.
        result = doc->dump(2);
        if (!parse_input(result)) return;
    } else if (mode == "TYPE")
        result = value->is_null() ? "NULL" : value->is_boolean() ? "BOOLEAN"
               : value->is_number() ? "NUMBER" : value->is_string() ? "STRING"
               : value->is_array() ? "ARRAY" : "OBJECT";
    else if (mode == "LENGTH") {
        if (!value->is_array() && !value->is_object()) {
            error("string(JSON LENGTH) requires an array or object", path_end);
            return;
        }
        result = std::to_string(value->size());
    } else if (mode == "MEMBER") {
        if (!value->is_object()) {
            error("string(JSON MEMBER) requires an object", path_end);
            return;
        }
        size_t item = 0;
        if (!index(args.back(), value->size(), item)) {
            error("string(JSON MEMBER) index is invalid or out of range", args.size());
            return;
        }
        result = std::next(value->begin(), item).key();
    } else if (value->is_null()) {
        result = "";
    } else if (value->is_boolean()) {
        result = value->get<bool>() ? "ON" : "OFF";
    } else if (value->is_string()) {
        result = value->get<string>();
    } else
        result = value->dump(2);
    if (!error_variable.empty()) sc.put(error_variable, "NOTFOUND");
    sc.put(args[1], result);
}
namespace {
bool decimal_digit(char c){return c>='0'&&c<='9';}
bool ordinary_natural_less(std::string_view a,std::string_view b){
    size_t i=0,j=0;
    while(i<a.size()&&j<b.size()){
        if(decimal_digit(a[i])&&decimal_digit(b[j])){
            auto end_a=i,end_b=j;
            while(end_a<a.size()&&decimal_digit(a[end_a]))++end_a;
            while(end_b<b.size()&&decimal_digit(b[end_b]))++end_b;
            // Input validation excludes multi-digit leading zeros. Comparing
            // run length then digits avoids any numeric conversion overflow.
            if(end_a-i!=end_b-j)return end_a-i<end_b-j;
            const auto x=a.substr(i,end_a-i),y=b.substr(j,end_b-j);
            if(x!=y)return x<y;
            i=end_a;j=end_b;
        }else{
            if(a[i]!=b[j])return static_cast<unsigned char>(a[i])<static_cast<unsigned char>(b[j]);
            ++i;++j;
        }
    }
    return i==a.size()&&j!=b.size();
}
void validate_ordinary_natural(const string& item,const Location& at,Context& ctx){
    ctx.tick(at,1+item.size()/64);
    for(size_t start=0;start<item.size();){
        if(!decimal_digit(item[start])){++start;continue;}
        auto end=start+1;
        while(end<item.size()&&decimal_digit(item[end]))++end;
        // GNU strverscmp's leading-zero/fractional ordering is outside this
        // initial static subset; do not silently substitute integer ordering.
        if(item[start]=='0'&&end-start>1)
            at.error("list(SORT COMPARE NATURAL) leading-zero numeric segments are unsupported");
        start=end;
    }
}
}
void list_sort(Scope &sc, const Strings &args, const Location &at, Context &ctx) {
    if (args.size() < 2 || (args.size() - 2) % 2)
        at.error("list(SORT) requires option-value pairs", "syntax");
    bool basename = false, natural = false, insensitive = false, descending = false;
    std::set<string> seen;
    for (size_t i = 2; i < args.size(); i += 2) {
        const auto &option = args[i], &value = args[i + 1];
        if (!seen.insert(option).second)
            at.error("duplicate list(SORT) option " + option, "syntax");
        if (option == "COMPARE" && (value == "STRING" || value == "FILE_BASENAME" || value == "NATURAL")) {
            basename = value == "FILE_BASENAME";
            natural = value == "NATURAL";
        }
        else if (option == "CASE" && (value == "SENSITIVE" || value == "INSENSITIVE"))
            insensitive = value == "INSENSITIVE";
        else if (option == "ORDER" && (value == "ASCENDING" || value == "DESCENDING"))
            descending = value == "DESCENDING";
        else
            at.error("unsupported list(SORT) option or value " + option + " " + value);
    }
    if (!sc.vars.contains(args[1]))
        return;
    const auto raw = sc.value(args[1]);
    if (raw.empty())
        return;
    auto items = list(raw, true);
    if(natural)for(const auto& item:items)validate_ordinary_natural(item,at,ctx);
    auto key = [&](const string &item) {
        string value = item;
        if (basename) {
            const auto slash = value.find_last_of("/\\");
            if (slash != string::npos)
                value.erase(0, slash + 1);
        }
        return insensitive ? lower(value) : value;
    };
    std::stable_sort(items.begin(), items.end(), [&](const string &a, const string &b) {
        ctx.tick(at, 1 + (a.size() + b.size()) / 64);
        auto left = key(a), right = key(b);
        if(natural)return descending?ordinary_natural_less(right,left):ordinary_natural_less(left,right);
        return descending ? right < left : left < right;
    });
    // The generic join omits a separator after a leading empty item.
    // CMake retains empty ordinary list positions.
    string sorted;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i) sorted += ';';
        sorted += items[i];
    }
    sc.put(args[1], sorted);
}
namespace {
string strip_generator_expressions(const string &value, const Location &at, Context &ctx) {
    ctx.tick(at, 1 + value.size() / 64);
    string retained;
    for (size_t i = 0; i < value.size();) {
        if (value.compare(i, 2, "$<") != 0) {
            retained += value[i++];
            continue;
        }
        const size_t begin = i;
        i += 2;
        size_t nesting = 1;
        while (i < value.size() && nesting != 0) {
            if (value.compare(i, 2, "$<") == 0) {
                ++nesting;
                i += 2;
            } else {
                if (value[i] == '>') --nesting;
                ++i;
            }
        }
        // An incomplete expression is literal, not a complete genex.
        if (nesting != 0) retained += value.substr(begin);
    }
    // CMake's GENEX_STRIP preprocessing removes empty list fields
    // from this string; list(TRANSFORM) still retains each position.
    string output;
    for (char c : retained) {
        if (c != ';' || (!output.empty() && output.back() != ';'))
            output += c;
    }
    if (!output.empty() && output.back() == ';') output.pop_back();
    return output;
}
}
void string_genex_strip(Scope &sc, const Strings &args, const Location &at, Context &ctx) {
    if (args.size() != 3 || args[2].empty())
        at.error("string(GENEX_STRIP) requires input and output variable", "syntax");
    sc.put(args[2], strip_generator_expressions(args[1], at, ctx));
}
namespace {
struct ListReplacementPart {
    int group = -1;
    string literal;
};
std::vector<ListReplacementPart> list_replacement(const string &expr, const Location &at) {
    std::vector<ListReplacementPart> parts;
    string literal;
    auto flush = [&] {
        if (!literal.empty()) parts.push_back({-1, std::exchange(literal, "")});
    };
    for (size_t i = 0; i < expr.size(); ++i) {
        if (expr[i] != '\\') {
            literal += expr[i];
            continue;
        }
        if (++i == expr.size())
            at.error("list(TRANSFORM REPLACE) incomplete replacement escape", "regex");
        const char c = expr[i];
        if (c >= '0' && c <= '9') {
            flush();
            parts.push_back({c - '0', {}});
        } else if (c == 'n')
            literal += '\n';
        else if (c == '\\')
            literal += '\\';
        else
            at.error("list(TRANSFORM REPLACE) unsupported replacement escape", "regex");
    }
    flush();
    return parts;
}
string replace_list_item(const string &item, const string &pattern,
                         const std::vector<ListReplacementPart> &parts, const Location &at,
                         Context &ctx) {
    string result;
    size_t offset = 0;
    auto append = [&](const string &text) {
        if (text.size() > 8 * 1024 * 1024 - result.size())
            at.error("list(TRANSFORM REPLACE) exceeds static variable size limit", "limit");
        result += text;
    };
    while (offset <= item.size()) {
        const auto remaining = item.substr(offset);
        const auto found = match(pattern, remaining, at, ctx);
        if (found.start == string::npos) {
            append(remaining);
            break;
        }
        if (found.size == 0)
            at.error("list(TRANSFORM REPLACE) matched an empty string", "regex");
        append(remaining.substr(0, found.start));
        for (const auto &part : parts) {
            if (part.group < 0) append(part.literal);
            else {
                const auto index = static_cast<size_t>(part.group);
                if (index >= found.present.size() || !found.present[index])
                    at.error("list(TRANSFORM REPLACE) references an absent capture", "regex");
                append(found.groups[index]);
            }
        }
        offset += found.start + found.size;
    }
    return result;
}
}
void list_transform(Scope &sc, const Strings &args, const Location &at, Context &ctx) {
    if (args.size() < 3)
        at.error("list(TRANSFORM) requires list and action", "syntax");
    const auto &action = args[2];
    const bool affix = action == "APPEND" || action == "PREPEND";
    const bool replace = action == "REPLACE";
    if (!affix && !replace && action != "TOLOWER" && action != "TOUPPER" && action != "STRIP" &&
        action != "GENEX_STRIP")
        at.error("unsupported list(TRANSFORM) action " + action);
    const size_t options = replace ? 5 : affix ? 4 : 3;
    if (args.size() < options)
        at.error("list(TRANSFORM) action requires a value", "syntax");
    string output = args[1], selector, regex;
    std::vector<int> indexes;
    bool output_seen = false;
    auto keyword = [](const string &arg) {
        return arg == "AT" || arg == "FOR" || arg == "REGEX" || arg == "OUTPUT_VARIABLE";
    };
    for (size_t i = options; i < args.size();) {
        const auto option = args[i++];
        if (option == "OUTPUT_VARIABLE") {
            if (output_seen || i == args.size() || args[i].empty() || keyword(args[i]))
                at.error("unsupported list(TRANSFORM) selector or output option");
            output = args[i++];
            output_seen = true;
        } else if (option == "REGEX") {
            if (!selector.empty())
                at.error("list(TRANSFORM) accepts only one selector", "syntax");
            if (i == args.size())
                at.error("list(TRANSFORM) REGEX requires a pattern", "syntax");
            selector = option;
            regex = args[i++];
        } else if (option == "AT" || option == "FOR") {
            if (!selector.empty())
                at.error("list(TRANSFORM) accepts only one selector", "syntax");
            selector = option;
            while (i < args.size() && !keyword(args[i]))
                indexes.push_back(number(args[i++], at, std::numeric_limits<int>::min(),
                                         std::numeric_limits<int>::max()));
            if ((selector == "AT" && indexes.empty()) ||
                (selector == "FOR" && (indexes.size() < 2 || indexes.size() > 3)))
                at.error("list(TRANSFORM) selector has invalid argument count", "syntax");
            if (selector == "FOR" && indexes.size() == 3 && indexes[2] <= 0)
                at.error("list(TRANSFORM) FOR step must be positive", "value");
        } else
            at.error("unsupported list(TRANSFORM) selector or output option");
    }
    const auto raw = sc.value(args[1]);
    auto items = raw.empty() ? Strings{} : list(raw, true);
    if (items.empty()) {
        // CMake validates the selector even when the input is absent.
        if (selector == "REGEX") (void)match(regex, "", at, ctx);
        sc.put(output, "");
        return;
    }
    std::vector<ListReplacementPart> replacement;
    if (replace) {
        (void)match(args[3], "", at, ctx);
        replacement = list_replacement(args[4], at);
    }
    const int size = static_cast<int>(items.size());
    auto normalize = [&](int index) {
        if (index < 0) index += size;
        if (index < 0 || index >= size)
            at.error("list(TRANSFORM) selector index out of range", "value");
        return index;
    };
    std::vector<int> selected;
    if (selector.empty()) {
        for (int i = 0; i < size; ++i) selected.push_back(i);
    } else if (selector == "AT") {
        for (auto index : indexes) selected.push_back(normalize(index));
    } else if (selector == "REGEX") {
        // Predicate only: unlike string(REGEX), no CMAKE_MATCH variables.
        for (int i = 0; i < size; ++i)
            if (match(regex, items[i], at, ctx).start != string::npos)
                selected.push_back(i);
    } else {
        const int first = normalize(indexes[0]), last = normalize(indexes[1]);
        const int step = indexes.size() == 3 ? indexes[2] : 1;
        if (first > last)
            at.error("list(TRANSFORM) FOR start exceeds stop", "value");
        for (int i = first;;) {
            selected.push_back(i);
            if (step > last - i) break;
            i += step;
        }
    }
    const string value = affix ? args[3] : string{};
    size_t combined = raw.size();
    for (auto index : selected) {
        auto &item = items[index];
        ctx.tick(at, 1 + (item.size() + value.size()) / 64);
        const auto old_size = item.size();
        item = action == "APPEND"  ? item + value
             : action == "PREPEND" ? value + item
             : action == "TOLOWER" ? lower(item)
             : action == "TOUPPER" ? upper(item)
             : action == "GENEX_STRIP" ? strip_generator_expressions(item, at, ctx)
             : replace ? replace_list_item(item, args[3], replacement, at, ctx)
                       : trim(item);
        combined = combined - old_size + item.size();
        if (combined > 8 * 1024 * 1024)
            at.error("list(TRANSFORM) exceeds static variable size limit", "limit");
    }
    string transformed;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i) transformed += ';';
        transformed += items[i];
    }
    sc.put(output, transformed);
}
void list_read(Scope &sc, const Strings &args, const Location &at) {
    const auto op = args.empty() ? string{} : args.front();
    if (!(op == "LENGTH" ? args.size() == 3 :
          op == "GET" ? args.size() >= 4 :
          (op == "JOIN" || op == "FIND") && args.size() == 4))
        at.error("list read operation has invalid arguments", "syntax");
    const auto raw = sc.value(args[1]);
    const auto items = raw.empty() ? Strings{} : list(raw, true);
    if (op == "LENGTH") {
        sc.put(args[2], std::to_string(items.size()));
        return;
    }
    if (op == "FIND") {
        const auto found = std::find(items.begin(), items.end(), args[2]);
        sc.put(args[3], found == items.end() ? "-1" : std::to_string(found - items.begin()));
        return;
    }
    string output;
    if (op == "GET") {
        if (!sc.vars.contains(args[1])) {
            sc.put(args.back(), "NOTFOUND");
            return;
        }
        if (items.empty())
            at.error("list(GET) requires a nonempty list", "value");
        const auto size = static_cast<int>(items.size());
        for (size_t i = 2; i + 1 < args.size(); ++i) {
            const int index = number(args[i], at, -size, size - 1);
            if (i > 2) output += ';';
            output += items.at(index < 0 ? size + index : index);
        }
    } else {
        for (size_t i = 0; i < items.size(); ++i) {
            if (i) output += args[2];
            output += items[i];
        }
    }
    sc.put(args.back(), output);
}
void list_sublist(Scope &sc, const Strings &args, const Location &at) {
    if (args.size() != 5)
        at.error("list(SUBLIST) requires a list, begin, length and output variable", "syntax");
    const auto value = sc.value(args[1]);
    if (value.empty()) {
        sc.put(args[4], "");
        return;
    }
    const auto items = list(value, true);
    const auto begin = static_cast<size_t>(number(args[2], at, 0, std::numeric_limits<int>::max()));
    const int length = number(args[3], at, -1, std::numeric_limits<int>::max());
    if (begin >= items.size())
        at.error("list(SUBLIST) begin is outside the list", "value");
    const auto count = length == -1 ? items.size() - begin :
                       std::min(static_cast<size_t>(length), items.size() - begin);
    // General join() skips leading empty elements; a CMake list cannot.
    string output;
    for (size_t i = 0; i < count; ++i) {
        if (i) output += ';';
        output += items[begin + i];
    }
    sc.put(args[4], output);
}
namespace {
void lexical_path_command(Scope &sc, const Strings &a, const Location &at, Context &ctx) {
    if (a.size() < 2 || a[1].empty() || !sc.vars.contains(a[1]))
        at.error("cmake_path requires an existing path variable", "path");
    const auto& op = a[0];
    if (op != "APPEND" && op != "NORMAL_PATH" && op != "GET" && op != "RELATIVE_PATH")
        at.error("unsupported static cmake_path operation " + op, "path");
    auto portable = [&](const string &value) {
        if (value.starts_with("//") || value.find_first_of("\\:;\r\n") != string::npos ||
            value.contains('\0'))
            at.error("unsupported nonportable or multiple cmake_path input", "path");
        ctx.tick(at, 1 + value.size() / 64);
        return path(value);
    };
    if (op == "GET") {
        if ((a.size() != 4 && a.size() != 5) || a.back().empty() ||
            (a.size() == 5 && (a[3] != "LAST_ONLY" ||
                              (a[2] != "EXTENSION" && a[2] != "STEM"))))
            at.error("malformed cmake_path GET component or output", "path");
        const auto input = portable(sc.value(a[1]));
        const auto &component = a[2];
        string result;
        if (component == "ROOT_NAME")
            result = u8(input.root_name());
        else if (component == "ROOT_DIRECTORY")
            result = u8(input.root_directory());
        else if (component == "ROOT_PATH")
            result = u8(input.root_path());
        else if (component == "RELATIVE_PART")
            result = u8(input.relative_path());
        else if (component == "PARENT_PATH")
            result = u8(input.parent_path());
        else if (component == "FILENAME")
            result = u8(input.filename());
        else if (component == "EXTENSION" || component == "STEM") {
            if (a.size() == 5)
                result = u8(component == "EXTENSION" ? input.extension() : input.stem());
            else {
                const auto filename = u8(input.filename());
                // Long extension means the first dot except a leading dot
                // in a hidden filename; standalone . and .. have none.
                const auto dot = filename.empty() || filename == "." || filename == ".."
                    ? string::npos : filename.find('.', filename.front() == '.' ? 1 : 0);
                if (component == "EXTENSION")
                    result = dot == string::npos ? "" : filename.substr(dot);
                else
                    result = filename.substr(0, dot);
            }
        } else
            at.error("unsupported cmake_path GET component " + component, "path");
        sc.put(a.back(), result);
        return;
    }
    size_t end = a.size();
    string output = a[1];
    const auto option = std::find(a.begin() + 2, a.end(), "OUTPUT_VARIABLE");
    if (option != a.end()) {
        end = static_cast<size_t>(option - a.begin());
        if (end + 2 != a.size() || a[end + 1].empty())
            at.error("cmake_path OUTPUT_VARIABLE requires one output name", "path");
        output = a[end + 1];
    }
    auto result = portable(sc.value(a[1]));
    if (op == "NORMAL_PATH") {
        if (end != 2)
            at.error("unexpected cmake_path NORMAL_PATH argument", "path");
        result = result.lexically_normal();
    } else if (op == "RELATIVE_PATH") {
        // CMake's default is the current source directory. This is strictly
        // lexical conversion, not a filesystem containment authorization.
        auto base = sc.dir;
        if (end == 4 && a[2] == "BASE_DIRECTORY")
            base = portable(a[3]);
        else if (end != 2)
            at.error("malformed cmake_path RELATIVE_PATH base directory", "path");
        result = result.lexically_relative(base);
    } else {
        for (size_t i = 2; i < end; ++i)
            result /= portable(a[i]);
    }
    auto value = u8(result);
    if (value.size() > 8 * 1024 * 1024)
        at.error("cmake_path output exceeds size limit", "limit");
    sc.put(output, value);
}
} // namespace

bool Project::variables(Scope &sc, const string &cmd, const Strings &a, const Location &at) {
    auto need = [&](size_t n) { expect(a, n, at, cmd); };
    if (cmd == "get_property" && a.size() >= 2 && a[1] == "VARIABLE") {
        if ((a.size() != 4 && a.size() != 5) || a[0].empty() ||
            a[2] != "PROPERTY" || a[3].empty() || (a.size() == 5 && a[4] != "SET"))
            at.error("expected a represented VARIABLE value or SET query", "property");
        const auto normal = sc.vars.find(a[3]);
        const auto cached = cache.find(a[3]);
        const bool present = normal != sc.vars.end() || cached != cache.end();
        if (a.size() == 5)
            sc.put(a[0], present ? "1" : "0");
        else if (normal != sc.vars.end())
            sc.put(a[0], normal->second);
        else if (cached != cache.end())
            sc.put(a[0], cached->second);
        else
            sc.vars.erase(a[0]);
        return true;
    }
    if (cmd == "get_property" && a.size() >= 2 && a[1] == "CACHE") {
        if ((a.size() != 5 && a.size() != 6) || a[0].empty() || a[2].empty() ||
            a[3] != "PROPERTY" || a[4] != "VALUE" ||
            (a.size() == 6 && a[5] != "SET"))
            at.error("expected a represented CACHE VALUE or SET query", "property");
        const auto entry = cache.find(a[2]);
        if (a.size() == 6)
            sc.put(a[0], entry == cache.end() ? "0" : "1");
        else if (entry == cache.end())
            sc.vars.erase(a[0]);
        else
            sc.put(a[0], entry->second);
        return true;
    }
    if ((cmd == "get_directory_property" && a.size() >= 2 &&
         (a[1] == "BUILDSYSTEM_TARGETS" || a[1] == "SUBDIRECTORIES" || a[1] == "IMPORTED_TARGETS")) ||
        (cmd == "get_property" && a.size() >= 4 && a[1] == "DIRECTORY" &&
         (a[3] == "BUILDSYSTEM_TARGETS" || a[3] == "SUBDIRECTORIES" || a[3] == "IMPORTED_TARGETS"))) {
        const bool general = cmd == "get_property";
        if (a[0].empty() || (!general && a.size() != 2) ||
            (general && ((a.size() != 4 && a.size() != 5) || a[2] != "PROPERTY" ||
                         (a.size() == 5 && a[4] != "SET"))))
            at.error("expected current-directory computed list value or SET query", "property");
        const auto &key = a[general ? 3 : 1];
        // Every processed buildsystem directory has a distinct virtual binary
        // directory, even if an explicit binary directory selects the same source.
        const auto &entries = key == "SUBDIRECTORIES" ? directory_children
                            : key == "IMPORTED_TARGETS" ? directory_imported_targets
                            : directory_target_names;
        const auto entry = entries.find(key == "BUILDSYSTEM_TARGETS" ? sc.dir : sc.binary);
        sc.put(a[0], general && a.size() == 5 ? "1" :
                      entry == entries.end() ? "" : join(entry->second, ";"));
        return true;
    }
    // Directory identity uses the interpreter's actual source and virtual
    // binary paths, not mutable variable bindings or physical output creation.
    if ((cmd == "get_directory_property" && a.size() >= 2 &&
         (a[1] == "SOURCE_DIR" || a[1] == "BINARY_DIR")) ||
        (cmd == "get_property" && a.size() >= 4 && a[1] == "DIRECTORY" &&
         (a[3] == "SOURCE_DIR" || a[3] == "BINARY_DIR"))) {
        const bool general = cmd == "get_property";
        if (a[0].empty() || (!general && a.size() != 2) ||
            (general && ((a.size() != 4 && a.size() != 5) || a[2] != "PROPERTY" ||
                         (a.size() == 5 && a[4] != "SET"))))
            at.error("expected current-directory path value or SET query", "property");
        const auto &key = a[general ? 3 : 1];
        sc.put(a[0], general && a.size() == 5 ? "1" : u8(key == "SOURCE_DIR" ? sc.dir : sc.binary));
        return true;
    }
    // The represented cache is project-wide; ordinary variable shadows do
    // not remove cache entries from this computed read-only list.
    if ((cmd == "get_directory_property" && a.size() >= 2 && a[1] == "CACHE_VARIABLES") ||
        (cmd == "get_property" && a.size() >= 4 && a[1] == "DIRECTORY" &&
         a[3] == "CACHE_VARIABLES")) {
        const bool general = cmd == "get_property";
        if (a[0].empty() || (!general && a.size() != 2) ||
            (general && ((a.size() != 4 && a.size() != 5) || a[2] != "PROPERTY" ||
                         (a.size() == 5 && a[4] != "SET"))))
            at.error("expected current-directory CACHE_VARIABLES value or SET query", "property");
        Strings names;
        for (const auto &[name, value] : cache)
            names.push_back(name);
        sc.put(a[0], general && a.size() == 5 ? "1" : join(names, ";"));
        return true;
    }
    // These computed directory properties are defined even when empty.
    if (cmd == "get_property" && a.size() >= 4 && a[1] == "DIRECTORY" &&
        (a[3] == "TESTS" || a[3] == "COMPILE_DEFINITIONS" ||
         a[3] == "COMPILE_OPTIONS" || a[3] == "LINK_OPTIONS")) {
        if ((a.size() != 4 && a.size() != 5) || a[0].empty() || a[2] != "PROPERTY" ||
            (a.size() == 5 && a[4] != "SET"))
            at.error("expected current-directory computed list value or SET query", "property");
        if (a.size() == 5) {
            sc.put(a[0], "1");
            return true;
        }
        return variables(sc, "get_directory_property", {a[0], a[3]}, at);
    }
    // Current directory queries can read the same inherited property model
    // used when constructing targets, without reading target-local additions.
    if (cmd == "get_directory_property" && a.size() >= 2) {
        const auto &key = a[1];
        if (key == "DEFINITION") {
            if (a.size() != 3 || a[0].empty() || a[2].empty())
                at.error("expected directory DEFINITION variable query", "property");
            sc.put(a[0], sc.value(a[2]));
            return true;
        }
        if (key == "TESTS") {
            if (a.size() != 2 || a[0].empty())
                at.error("expected current directory TESTS property query", "property");
            Strings names;
            for (const auto &[name, test] : tests)
                if (test.directory == sc.dir)
                    names.push_back(name);
            sc.put(a[0], join(names, ";"));
            return true;
        }
        if (key == "COMPILE_DEFINITIONS" || key == "COMPILE_OPTIONS" || key == "LINK_OPTIONS") {
            if (a.size() != 2 || a[0].empty())
                at.error("expected current directory list property query", "property");
            Strings entries;
            for (const auto &piece : sc.defaults.get(key)) {
                auto value = piece.value;
                if (key == "COMPILE_DEFINITIONS" && value.starts_with("-D"))
                    value.erase(0, 2);
                entries.push_back(std::move(value));
            }
            sc.put(a[0], join(entries, ";"));
            return true;
        }
    }
    if (cmd == "set" || cmd == "unset") {
        need(1);
        auto name = a[0];
        if (name.starts_with("ENV{"))
            at.error("environment mutation requires a manual rule", "environment");
        auto to = &sc;
        size_t end = a.size();
        if (end > 1 && a.back() == "PARENT_SCOPE") {
            if (!sc.parent)
                at.error("PARENT_SCOPE without parent", "scope");
            to = sc.parent;
            --end;
        }
        auto where = std::find(a.begin() + 1, a.begin() + end, "CACHE");
        bool cached = where != a.begin() + end;
        if (cached) {
            end = static_cast<size_t>(where - a.begin());
            if (cmd == "set" && end + 2 >= a.size())
                at.error("cache entry lacks type or comment", "syntax");
        }
        if (cmd == "unset" || (!cached && end == 1)) {
            if (cached)
                cache.erase(name);
            if (cache.contains(name))
                to->put(name, cache.at(name));
            else
                to->vars.erase(name);
        } else {
            string value = join(slice(a, 1, end), ";");
            if (cached) {
                if (!cache.contains(name) || a.back() == "FORCE")
                    cache[name] = value;
                value = cache.at(name);
            }
            to->put(name, value);
        }
    } else if (cmd == "option" || cmd == "cmake_dependent_option") {
        need(cmd == "option" ? 2 : 5);
        if (cmd == "option" && a.size() > 3)
            at.error("ambiguous option", "syntax");
        auto val = a.size() < 3 ? "OFF" : a[2];
        if (cmd != "option") {
            for (auto &condition_text : list(a[3])) {
                Command cond{"if", at, {}};
                for (auto &item : words(condition_text, at))
                    cond.args.push_back({item, Form::raw, at});
                if (!condition(sc, cond)) {
                    sc.put(a[0], a[4]);
                    return true;
                }
            }
        }
        if (ctx.consumer.selected() && !sc.vars.contains(a[0]) && !cache.contains(a[0])) {
            auto prefix = upper(sc.value("PROJECT_NAME")) + "_";
            auto key = upper(a[0]);
            // Apply a static, tests-off subproject policy only to switches
            // owned by this project and its declared direct dependencies.
            if (key == prefix + "INSTALL" || key == prefix + "BUILD_TESTS" ||
                key == prefix + "BUILD_EXAMPLES" || key == prefix + "BUILD_TESTING" ||
                key == prefix + "BUILD_SHARED")
                ctx.selections[a[0]] = "OFF";
            for (auto &[_, spec] : ctx.imports.items()) {
                auto dep = upper(spec.at("package").get<string>());
                if (key == prefix + dep + "_EXTERNAL" || key == prefix + "USE_EXTERNAL_" + dep)
                    ctx.selections[a[0]] = "ON";
            }
            if (ctx.selections.contains(a[0]))
                sc.put(a[0], ctx.selections.at(a[0]));
        }
        if (!sc.vars.contains(a[0]))
            sc.put(a[0], cache.contains(a[0]) ? cache.at(a[0]) : (truth(val) ? "ON" : "OFF"));
        cache.try_emplace(a[0], sc.value(a[0]));
    } else if (cmd == "cmake_path")
        lexical_path_command(sc, a, at, ctx);
    else if (cmd == "cmake_parse_arguments")
        parse_arguments(sc, a, at);
    else if (cmd == "math") {
        math_expression(sc, a, at);
    } else if (cmd == "list") {
        need(2);
        auto &op = a[0], &key = a[1];
        if (op == "SUBLIST") {
            list_sublist(sc, a, at);
            return true;
        }
        if (op == "LENGTH" || op == "JOIN" || op == "GET" || op == "FIND") {
            list_read(sc, a, at);
            return true;
        }
        if (op == "TRANSFORM") {
            list_transform(sc, a, at, ctx);
            return true;
        }
        if (op == "SORT") {
            list_sort(sc, a, at, ctx);
            return true;
        }
        auto v = list(sc.value(key));
        auto index = [&](const string &s, bool insert = false) {
            int size = static_cast<int>(v.size());
            int i = number(s, at, -size, size - (insert ? 0 : 1));
            return i < 0 ? i + size : i;
        };
        if (op == "APPEND" || op == "PREPEND")
            v.insert(op == "APPEND" ? v.end() : v.begin(), a.begin() + 2, a.end());
        else if (op == "INSERT") {
            need(4);
            v.insert(v.begin() + index(a[2], true), a.begin() + 3, a.end());
        } else if (op == "REMOVE_AT") {
            std::set<int, std::greater<>> indices;
            for (auto &s : slice(a, 2))
                indices.insert(index(s));
            for (int i : indices)
                v.erase(v.begin() + i);
        } else if (op == "REMOVE_ITEM") {
            std::set<string> items(a.begin() + 2, a.end());
            std::erase_if(v, [&](auto &s) { return items.contains(s); });
        } else if (op == "REMOVE_DUPLICATES") {
            std::set<string> found;
            std::erase_if(v, [&](auto &s) { return !found.insert(s).second; });
        } else if (op == "REVERSE")
            std::reverse(v.begin(), v.end());
        else if (op == "POP_FRONT" || op == "POP_BACK") {
            for (size_t i = 2; i < std::max<size_t>(a.size(), 3); ++i) {
                if (v.empty()) {
                    if (i < a.size())
                        sc.vars.erase(a[i]);
                    continue;
                }
                auto it = op == "POP_FRONT" ? v.begin() : v.end() - 1;
                if (i < a.size())
                    sc.put(a[i], *it);
                v.erase(it);
            }
        } else if (op == "FILTER") {
            need(5);
            if ((a[2] != "INCLUDE" && a[2] != "EXCLUDE") || a[3] != "REGEX")
                at.error("invalid list(FILTER)", "syntax");
            std::erase_if(v, [&](auto &s) {
                return (match(a[4], s, at, ctx).start != string::npos) == (a[2] == "EXCLUDE");
            });
        } else
            at.error("unsupported list operation " + op);
        sc.put(key, join(v, ";"));
    } else if (cmd == "string") {
        need(2);
        auto &op = a[0];
        if (op == "APPEND" || op == "PREPEND" || op == "CONCAT") {
            string value = join(slice(a, 2), "");
            auto previous = sc.value(a[1]);
            sc.put(a[1], op == "APPEND"    ? previous + value
                         : op == "PREPEND" ? value + previous
                                           : value);
        } else if (op == "TOLOWER" || op == "TOUPPER" || op == "STRIP" || op == "LENGTH") {
            need(3);
            auto &v = a[1];
            sc.put(a[2], op == "TOLOWER"   ? lower(v)
                         : op == "TOUPPER" ? upper(v)
                         : op == "STRIP"   ? trim(v)
                                           : std::to_string(v.size()));
        } else if (op == "GENEX_STRIP") {
            string_genex_strip(sc, a, at, ctx);
        } else if (op == "JSON") {
            string_json_read(sc, a, at, ctx);
        } else if (op == "CONFIGURE") {
            configure_string(ctx, sc, a, at);
        } else if (op == "JOIN") {
            string_join(sc, a, at, ctx);
        } else if (op == "ASCII") {
            string_ascii(sc, a, at, ctx);
        } else if (op == "HEX") {
            string_hex(sc, a, at, ctx);
        } else if (op == "MAKE_C_IDENTIFIER") {
            string_make_c_identifier(sc, a, at);
        } else if (op == "REPEAT") {
            string_repeat(sc, a, at, ctx);
        } else if (op == "COMPARE") {
            string_compare(sc, a, at);
        } else if (op == "REPLACE") {
            need(5);
            auto s = join(slice(a, 4), "");
            replace_all(s, a[1], a[2]);
            sc.put(a[3], s);
        } else if (op == "SUBSTRING") {
            need(5);
            int b = number(a[2], at, 0, int(a[1].size())), n = number(a[3], at, -1, 1 << 28);
            sc.put(a[4], a[1].substr(b, n < 0 ? string::npos : size_t(n)));
        } else if (op == "FIND") {
            string_find(sc, a, at);
        } else if (op == "REGEX") {
            if(a[1]=="QUOTE"){
                string_regex_quote(sc,a,at,ctx);
                return true;
            }
            need(5);
            bool replace = a[1] == "REPLACE";
            if (!replace && a[1] != "MATCH" && a[1] != "MATCHALL")
                at.error("unsupported string(REGEX) operation");
            if (replace)
                need(6);
            auto key = a[replace ? 4 : 3], rest = join(slice(a, replace ? 5 : 4), "");
            string output;
            while (true) {
                auto found = match(a[2], rest, at, ctx);
                if (found.start == string::npos) {
                    if (replace)
                        output += rest;
                    if (output.empty())
                        save_match(sc, found);
                    break;
                }
                save_match(sc, found);
                if (!replace) {
                    if (!output.empty())
                        output += ';';
                    output += found.groups[0];
                    if (a[1] == "MATCH")
                        break;
                } else {
                    output.append(rest, 0, found.start);
                    for (size_t i = 0; i < a[3].size(); ++i) {
                        if (a[3][i] == '\\' && i + 1 < a[3].size() && a[3][i + 1] >= '0' &&
                            a[3][i + 1] <= '9') {
                            size_t group = a[3][++i] - '0';
                            if (group < found.groups.size())
                                output += found.groups[group];
                        } else
                            output += a[3][i];
                        if (output.size() > 8 * 1024 * 1024)
                            at.error("regex expansion too large", "limit");
                    }
                }
                if (!found.size)
                    at.error("empty global regex match", "regex");
                rest.erase(0, found.start + found.size);
                ctx.tick(at, 1 + rest.size() / 128);
            }
            sc.put(key, output);
        } else
            at.error("unsupported string operation " + op);
    } else
        return false;
    return true;
}
} // namespace cx::migration::cmake
