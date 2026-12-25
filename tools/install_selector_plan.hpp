// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace cx::installer {
struct WindowsInstallError : std::invalid_argument {
    bool json;
    explicit WindowsInstallError(const char *message, bool json_requested = false)
        : std::invalid_argument(message), json(json_requested) {}
    // All messages originate in fixed diagnostic literals below. In particular
    // never interpolate the user-provided prefix, option name or option value.
    std::string report() const {
        return std::string(R"({"format":"cx-error/1","schema":1,"ok":false,"status":"failed","command":"install","exitCode":1,"error":{"code":"arguments","message":")") +
               what() + R"("},"diagnostics":[]})";
    }
};
// Pure Windows selector argument mapping. No platform API, file access,
// release record, package extraction or command execution occurs here.
inline std::vector<std::wstring> windows_install_args(
    const std::wstring &root, std::wstring_view action,
    const std::vector<std::wstring> &options) {
    if (root.empty() || (action != L"upgrade" && action != L"uninstall"))
        throw WindowsInstallError("invalid installer action or prefix");
    std::vector<std::wstring> args{L"-NoProfile", L"-ExecutionPolicy", L"Bypass", L"-File",
                                   root + L"\\libexec\\install.ps1", L"-Prefix", root};
    bool uninstall = action == L"uninstall", rollback = false, purge = false, json = false;
    bool duplicate_value = false;
    std::set<std::wstring> value_options;
    if (uninstall) args.push_back(L"-Uninstall");
    for (size_t i = 0; i < options.size(); ++i) {
        const auto &value = options[i];
        if (value == L"--json") { json = true; args.push_back(L"-Json"); }
        else if (value == L"--offline") args.push_back(L"-Offline");
        else if (value == L"--rollback") { rollback = true; args.push_back(L"-Rollback"); }
        else if (value == L"--uninstall") {
            if (!uninstall) args.push_back(L"-Uninstall");
            uninstall = true;
        }
        else if (value == L"--purge") { purge = true; args.push_back(L"-Purge"); }
        else if (value == L"--no-modify-path") args.push_back(L"-NoModifyPath");
        else if (value == L"--from" || value == L"--record-sha256" || value == L"--version" ||
                 value == L"--channel" || value == L"--index" || value == L"--index-sha256" ||
                 value == L"--archive") {
            if (++i == options.size()) throw WindowsInstallError("missing installer option value", json);
            // PowerShell scalar parameters cannot be bound more than once.
            // Continue consuming recognized tokens so a later --json still
            // selects the structured diagnostic for the duplicate.
            if (!value_options.insert(value).second) duplicate_value = true;
            args.push_back(value == L"--from" ? L"-From" : value == L"--record-sha256" ? L"-RecordSha256" :
                           value == L"--version" ? L"-Version" : value == L"--channel" ? L"-Channel" :
                           value == L"--index" ? L"-Index" : value == L"--index-sha256" ? L"-IndexSha256" :
                           L"-Archive");
            args.push_back(options[i]);
        } else throw WindowsInstallError("unsupported installer option", json);
    }
    if (duplicate_value) throw WindowsInstallError("installer option may be specified only once", json);
    if (rollback && uninstall) throw WindowsInstallError("choose rollback or uninstall", json);
    if (purge && !uninstall) throw WindowsInstallError("--purge requires uninstall", json);
    return args;
}
} // namespace cx::installer
