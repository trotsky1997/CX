#include "diagnostic.hpp"
#include <iostream>
#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstdio>
#include <sstream>
#include <syncstream>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace cx {
namespace {
// A diagnostic can contain user-provided names, source code and #error
// strings. Never pass terminal controls or bidi overrides to the display.
string plain(std::string_view text, size_t limit = 300, bool source = false,
             std::vector<int> *columns = nullptr) {
    string result;
    size_t cells = 0;
    for (size_t i = 0; i < text.size();) {
        if (cells >= limit) {
            result += "...";
            break;
        }
        if (columns)
            (*columns)[i] = static_cast<int>(cells + 1);
        size_t begin = i;
        unsigned char c = text[i++];
        if (c < 0x80) {
            if (c == '\t' && source) {
                auto n = 8 - cells % 8;
                result.append(n, ' ');
                cells += n;
            } else {
                result += c == '\n' || c == '\t' || c == '\r'
                              ? ' ' : c < 0x20 || c == 0x7f ? '?' : char(c);
                ++cells;
            }
            continue;
        }
        size_t n = c >= 0xc2 && c < 0xe0 ? 1 : c >= 0xe0 && c < 0xf0 ? 2
                                              : c >= 0xf0 && c < 0xf5 ? 3 : 0;
        unsigned u = c & (0x7f >> (n + 1));
        bool valid = n && n <= text.size() - i;
        for (size_t j = 0; j < n && valid; ++j) {
            unsigned char k = text[i];
            valid = (k & 0xc0) == 0x80;
            if (valid) {
                u = (u << 6) | (k & 63);
                ++i;
            }
        }
        if (!valid || (n == 2 && u < 0x800) || (n == 3 && u < 0x10000) ||
            (u >= 0xd800 && u < 0xe000) || u > 0x10ffff || u < 0xa0 || u == 0x061c ||
            (u >= 0x200b && u <= 0x200f) || (u >= 0x2028 && u <= 0x202e) ||
            (u >= 0x2066 && u <= 0x2069) || u == 0xfeff) {
            result += '?';
            ++cells;
            continue;
        }
        result.append(text.substr(begin, i - begin));
        if (u >= 0x0300 && u <= 0x036f)
            continue;
        cells += (u >= 0x2e80 && u <= 0xa4cf) || (u >= 0xac00 && u <= 0xd7a3) ||
                         (u >= 0xf900 && u <= 0xfaff) || (u >= 0xff01 && u <= 0xff60) ||
                         (u >= 0x1f300 && u <= 0x1faff) || (u >= 0x20000 && u < 0x40000)
                     ? 2 : 1;
    }
    if (columns)
        (*columns)[text.size()] = static_cast<int>(cells + 1);
    return result;
}

void columns_for(Json &row) {
    if (!row.is_object() || !row.contains("source") || row.value("locationPrecision", "") == "line")
        return;
    string source = row.value("excerpt", "");
    int col = row.value("column", 0);
    if (source.empty() || col <= 0 || source.size() > 2048)
        return;
    auto unit = row.value("columnUnit", "backend");
    if (row.value("provenance", "") == "sarif" && unit == "backend")
        unit = "display";
    if (row.value("provenance", "") == "cppfront" && unit == "backend")
        unit = "byte";
    row["columnUnit"] = unit;
    // Unknown compiler column units coincide for printable ASCII. For
    // everything else leave offsets absent unless the compiler specifies
    // how to interpret them.
    if (unit != "display" && unit != "byte" &&
        std::any_of(source.begin(), source.end(), [](unsigned char c) { return c < 32 || c >= 127; }))
        return;
    std::vector<int> columns(source.size() + 1, 0);
    plain(source, 16385, true, &columns);
    auto locate = [&](int c, const char *key, const char *cell_key) {
        if (c <= 0)
            return;
        if (unit == "byte") {
            if (static_cast<size_t>(c) <= columns.size() && columns[c - 1]) {
                row[key] = c;
                row[cell_key] = columns[c - 1];
            }
            return;
        }
        auto it = std::find(columns.begin(), columns.end(), c);
        if (it != columns.end() && std::find(it + 1, columns.end(), c) == columns.end())
            row[key] = it - columns.begin() + 1;
    };
    locate(col, "byteColumn", "displayColumn");
    auto line = row.value("line", 0);
    if (row.value("endLine", line) == line)
        locate(row.value("endColumn", 0), "endByteColumn", "endDisplayColumn");
    if (row.value("code", "") == "CX4002" && row.contains("name") &&
        row.contains("byteColumn")) {
        auto n = row.at("name").get<string>();
        auto begin = row["byteColumn"].get<size_t>() - 1;
        if (begin >= source.size() || n.empty())
            return;
        // Restore the spelling only if the backend's UCN label can be
        // decoded as exactly this source identifier.
        string decoded;
        for (size_t i = 0; i < n.size();) {
            if (n[i] != '\\') {
                decoded += n[i++];
                continue;
            }
            if (n.size() - i < 10 || n[i + 1] != 'U')
                return;
            unsigned u = 0;
            auto got = std::from_chars(n.data() + i + 2, n.data() + i + 10, u, 16);
            if (got.ec != std::errc{} || got.ptr != n.data() + i + 10 || u < 128 ||
                u > 0x10ffff || (u >= 0xd800 && u <= 0xdfff))
                return;
            i += 10;
            if (u <= 0x7ff)
                decoded += static_cast<char>(0xc0 | (u >> 6));
            else {
                if (u > 0xffff) {
                    decoded += static_cast<char>(0xf0 | (u >> 18));
                    decoded += static_cast<char>(0x80 | ((u >> 12) & 63));
                } else
                    decoded += static_cast<char>(0xe0 | (u >> 12));
                decoded += static_cast<char>(0x80 | ((u >> 6) & 63));
            }
            decoded += static_cast<char>(0x80 | (u & 63));
        }
        auto end = begin + decoded.size();
        if (end <= source.size() && source.compare(begin, decoded.size(), decoded) == 0 &&
            columns[end] && (!row.contains("endByteColumn") || row.at("endByteColumn") == end + 1)) {
            auto token = source.substr(begin, decoded.size());
            row["endByteColumn"] = end + 1;
            row["endColumn"] = unit == "byte" ? static_cast<int>(end + 1) : columns[end];
            row["endLine"] = row.at("line");
            if (unit == "byte")
                row["endDisplayColumn"] = columns[end];
            row["name"] = token;
            row["title"] = "Cannot find '" + token + "' in this scope";
        }
    }
}

bool color_terminal() {
    if (!env("NO_COLOR").empty() || env("TERM") == "dumb")
        return false;
#ifdef _WIN32
    return _isatty(2) && (!env("WT_SESSION").empty() || !env("ANSICON").empty());
#else
    return isatty(STDERR_FILENO);
#endif
}

string file_name(const Json &r) {
    auto source = r.value("source", "");
    if (source.empty())
        return {};
    try {
        auto file = path(source);
        auto relative = file.lexically_relative(fs::current_path());
        if (!relative.empty() && *relative.begin() != "..")
            return plain(u8(relative), 384);
    } catch (const std::exception &) {
    }
    return plain(source, 384);
}

bool failure_severity(const string& level) {
    return level == "error" || level == "fatal" || level == "fatal error";
}

struct View {
    std::ostringstream stream;
    const bool color;
    explicit View(bool use_color) : color(use_color) {}
    string paint(const string &s, const char *style) const {
        return color ? string("\033[") + style + "m" + s + "\033[0m" : s;
    }
    void location(const Json &row, const string &label, const char *ink) {
        auto name = file_name(row);
        if (name.empty())
            return;
        auto line = row.value("line", 0);
        auto col = row.value("column", 0);
        bool precise = row.value("locationPrecision", "") != "line";
        col = row.value("displayColumn", col);
        stream << "  " << paint("-->", "36") << " " << name;
        if (line > 0) {
            stream << ":" << line;
            if (precise && col > 0)
                stream << ":" << col;
        }
        if (!label.empty())
            stream << "  " << paint(plain(label, 120), ink);
        stream << "\n";
        auto source = row.value("excerpt", "");
        if (line <= 0 || source.empty() || col > 200)
            return;
        auto number = std::to_string(line);
        string margin(number.size() + 2, ' ');
        stream << " " << paint(number, "36") << " " << paint("| ", "36")
               << plain(source, std::max(120, col + 28), true) << '\n';
        if (!precise || col <= 0)
            return;
        const auto unit = row.value("columnUnit", "backend");
        // The reported coordinate remains in the header, but the caret is
        // measured in display cells. An unmapped byte position or unknown
        // backend column on a non-ASCII/tabbed line is not a display offset.
        const bool ascii_coincident = unit != "byte" &&
            std::all_of(source.begin(), source.end(), [](unsigned char c) {
                return c >= 32 && c < 127;
            }) && static_cast<size_t>(col) <= source.size() + 1;
        if (!row.contains("displayColumn") && unit != "display" && !ascii_coincident)
            return;
        int end = row.value("endDisplayColumn", unit == "byte" ? col : row.value("endColumn", col));
        int length = row.value("endLine", line) == line && end > col ? end - col : 1;
        stream << margin << paint("| ", "36") << string(size_t(col - 1), ' ')
               << paint("^" + string(size_t(std::min(60, length) - 1), '~'), ink) << '\n';
    }
    void detail(const string &name, const string &message, const char *ink = "36") {
        if (message.empty())
            return;
        auto prefix = "  " + name;
        prefix.append(10 - std::min<size_t>(prefix.size(), 9), ' ');
        std::istringstream words(plain(message, 480));
        size_t width = 0;
        stream << paint(prefix, ink);
        string word;
        while (words >> word) {
            if (width && width + 1 + word.size() > 84) {
                stream << "\n          ";
                width = 0;
            }
            if (width) {
                stream << ' ';
                ++width;
            }
            stream << word;
            width += word.size();
        }
        stream << "\n";
    }
    void item(const Json &row) {
        auto level = row.value("severity", "error");
        auto code = row.value("code", "");
        auto ink = failure_severity(level) ? "1;31" : "1;33";
        auto title = row.value("title", row.value("message", ""));
        auto banner = level;
        if (!code.empty() && code != "compiler" && code != "cppfront")
            banner += "[" + code + "]";
        stream << paint(plain(banner, 64), ink) << " " << paint(plain(title, 190), "1") << '\n';
        const auto primary_role = row.value("primaryRole", "");
        location(row, primary_role == "detectedAt" ? "detected here" :
                      primary_role == "instantiation" ? "instantiated here" : "", ink);
        size_t extra = 0;
        size_t instantiations = 0;
        size_t requirements = 0;
        if (row.contains("related")) {
            for (auto &note : row.at("related")) {
                auto role = note.value("role", "");
                if (role == "origin")
                    location(note, "created here", "36");
                else if (role == "stateChange")
                    location(note, code == "CX2002" ? "ownership transferred here" : "state changed here",
                             "36");
                else if (role == "possibleLaterUse")
                    location(note, "same name appears later", "33");
                else if (role == "context")
                    location(note, "previous line", "36");
                else if (role == "declaration" && extra++ < 2)
                    location(note, note.value("message", ""), "36");
                else if (code == "CX4006" && role == "failedRequirement" && requirements < 2) {
                    if (note.value("source", "").empty()) continue;
                    ++requirements;
                    location(note, "requirement failed here", "36");
                    // The primary why text may be a specialized summary; keep
                    // other explicit requirement messages available inline.
                    if (note.value("message", "") != row.value("failedRequirement", ""))
                        detail("requires", note.value("message", ""));
                }
                else if (role == "instantiation" && instantiations < 2) {
                    // The promoted primary site may also occur as a related
                    // frame. Do not repeat that exact location in the view.
                    if (note.value("source", "") == row.value("source", "") &&
                        note.value("line", 0) == row.value("line", 0) &&
                        note.value("column", 0) == row.value("column", 0)) continue;
                    if (note.value("source", "").empty()) continue;
                    ++instantiations;
                    location(note, note.value("message", "instantiation context"), "36");
                }
            }
        }
        if (row.contains("failedRequirement"))
            detail("why", row.at("failedRequirement").get<string>());
        else if (row.contains("explanation"))
            detail("why", row.at("explanation").get<string>());
        if (row.contains("actions") && row.at("actions").is_array()) {
            for (const auto &action : row.at("actions")) {
                if (!action.is_object() || !action.contains("title") ||
                    !action.at("title").is_string()) continue;
                const auto title = action.at("title").get<string>();
                if (title.empty()) continue;
                const bool review = action.contains("applicability") && action.at("applicability") == "review";
                if (!review && !action.contains("edits")) continue;
                // Review-only guidance may deliberately have no edits.
                // Retain its explicit conditions without suggesting automatic application.
                detail("review", title, "32");
                if (review && action.contains("requires") && action.at("requires").is_array()) {
                    string conditions;
                    for (const auto &condition : action.at("requires")) {
                        if (!condition.is_string() || condition.get_ref<const string&>().empty()) continue;
                        if (!conditions.empty()) conditions += "; ";
                        conditions += condition.get_ref<const string&>();
                    }
                    detail("if", conditions, "32");
                }
                break;
            }
        }
        if (row.contains("suggestions") && !row.at("suggestions").empty())
            detail("help", row.at("suggestions").front().get<string>(), "32");
        if (row.contains("related") && code == "CX4005") {
            for (auto &note : row.at("related"))
                if (note.value("role", "") == "candidate" && extra++ < 2) {
                    // Keep the actual reported candidate location alongside
                    // its existing needs explanation when one is available.
                    location(note, "candidate reported here", "36");
                    detail("needs", note.value("message", ""));
                }
        }
    }
};
} // namespace

void describe_locations(Json &records) {
    for (auto &r : records) {
        columns_for(r);
        if (r.contains("related"))
            for (auto &note : r.at("related"))
                columns_for(note);
    }
}

string render_diagnostics(const Json &records, bool color) {
    View view(color);
    size_t printed = 0;
    auto selected = [](const Json &row) {
        if (!row.is_object()) return false;
        const auto selection = row.find("displaySelection");
        if (selection == row.end() || !selection->is_object() ||
            selection->value("schema", string{}) != "cx-diagnostic-pattern-display/1") return true;
        const auto visible = selection->find("visible");
        return visible == selection->end() || !visible->is_boolean() || visible->get<bool>();
    };
    const size_t available = std::count_if(records.begin(), records.end(), selected);
    // Keep the first actionable failure ahead of cascades and incidental warnings.
    for (bool errors : {true, false})
        for (const auto &row : records) {
            if (!selected(row) || failure_severity(row.value("severity", "")) != errors || printed >= 5)
                continue;
            if (printed++)
                view.stream << "\n";
            view.item(row);
        }
    if (available > printed)
        view.stream << "\n  " << available - printed << " more diagnostics. "
                    << "Use --json for all records or -v for backend output.\n";
    if (records.size() > available)
        view.stream << "\n  " << records.size() - available
                    << " diagnostics hidden by configuration. All records remain available with --json; "
                       "the operation status is unchanged.\n";
    return view.stream.str();
}
void print_diagnostics(const Json &records) {
    auto body = render_diagnostics(records, color_terminal());
    if (!body.empty())
        std::osyncstream(std::cerr) << body;
}
} // namespace cx
