// SPDX-License-Identifier: Apache-2.0
#include "safety.hpp"
#include <climits>
#include <string_view>

namespace cx {
namespace {
// Read one :digits field backwards. A syntactically valid overflow still
// chooses the greedy match. GNU and Native then handle the range differently.
bool field(const string &line, size_t &end, int &number) {
    size_t begin = end;
    while (begin && line[begin - 1] >= '0' && line[begin - 1] <= '9')
        --begin;
    if (begin == end || !begin || line[begin - 1] != ':')
        return false;
    number = 0;
    for (size_t i = begin; i < end; ++i) {
        int digit = line[i] - '0';
        if (number > (INT_MAX - digit) / 10) {
            number = -1;
            break;
        }
        number = 10 * number + digit;
    }
    end = begin - 1;
    return true;
}

string warning_code(const string &text) {
    if (text.size() >= 5 && text.back() == ']') {
        const size_t prior = text.rfind(']', text.size() - 2);
        const size_t open = text.find("[-W", prior == string::npos ? 0 : prior + 1);
        if (open != string::npos && open <= text.size() - 5)
            return text.substr(open + 1, text.size() - open - 2);
    }
    return "compiler";
}

// A source path may itself contain locations, drive letters or spaces.
// Scan candidate separators from right to left and try the GNU grammar
// first, even on a line starting with the Native "ERROR: " prefix.
bool diagnostic(const string &line, bool native, Json &rows) {
    const size_t start = native ? 7 : 0;
    if (native && !line.starts_with("ERROR: "))
        return false;
    for (size_t i = line.size(); i > start; --i) {
        if (line[i - 1] != ':' || i == line.size() || line[i] != ' ')
            continue;
        size_t message = i + 1;
        string severity;
        if (native) {
            if (message == line.size())
                continue;
            severity = "error";
        } else {
            std::string_view tail(line.data() + message, line.size() - message);
            for (std::string_view label : {"fatal error: ", "error: ", "warning: ", "note: "}) {
                if (tail.starts_with(label)) {
                    severity = line.substr(message, label.size() - 2);
                    message += label.size();
                    break;
                }
            }
            if (severity.empty())
                continue;
        }
        size_t end = i - 1;
        int row, column;
        if (!field(line, end, column) || !field(line, end, row) || end <= start)
            continue;
        if (native && (row <= 0 || column <= 0))
            return true;
        if (row < 0 || column < 0)
            throw std::out_of_range("stoi");
        const string text = line.substr(message);
        const string code = native ? string("compiler") : warning_code(text);
        rows.push_back({{"source", line.substr(start, end - start)}, {"line", row},
                        {"column", column}, {"severity", severity}, {"message", text}, {"code", code}});
        return true;
    }
    return false;
}
} // namespace

Json compiler_messages(const string &output) {
    Json rows = Json::array();
    size_t next = 0;
    while (next < output.size()) {
        const size_t begin = next;
        const size_t lf = output.find('\n', begin);
        size_t end = lf == string::npos ? output.size() : lf;
        next = lf == string::npos ? end : lf + 1;
        if (end > begin && output[end - 1] == '\r')
            --end;
        const string line = output.substr(begin, end - begin > 8192 ? 8192 : end - begin);
        if (line.find('\r') == string::npos &&
            (diagnostic(line, false, rows) || diagnostic(line, true, rows)))
            continue;
        if (line.starts_with("fix-it:") && !rows.empty())
            rows.back()["fixits"].push_back(line.substr(7));
        else if (line.starts_with("cx[") && !line.starts_with("cx[compiler]"))
            rows.push_back({{"severity", "error"}, {"message", line},
                            {"code", line.substr(3, line.find(']') - 3)}});
    }
    annotate_safety(rows);
    return rows;
}
} // namespace cx
