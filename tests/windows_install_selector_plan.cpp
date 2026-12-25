// SPDX-License-Identifier: Apache-2.0
#include "install_selector_plan.hpp"
#include <cassert>

int main() {
    using cx::installer::windows_install_args;
    using Args = std::vector<std::wstring>;
    const std::wstring prefix = L"C:\\User Space\\CX";
    const Args common{L"-NoProfile", L"-ExecutionPolicy", L"Bypass", L"-File",
                      prefix + L"\\libexec\\install.ps1", L"-Prefix", prefix};
    auto expect = [&](std::wstring_view action, const Args &input, const Args &tail) {
        auto expected = common;
        expected.insert(expected.end(), tail.begin(), tail.end());
        assert(windows_install_args(prefix, action, input) == expected);
    };
    expect(L"upgrade", {L"--offline", L"--from", L"C:\\Local Asset", L"--record-sha256", L"opaque",
                         L"--channel", L"preview", L"--version", L"0.1.0", L"--json", L"--no-modify-path"},
                      {L"-Offline", L"-From", L"C:\\Local Asset", L"-RecordSha256", L"opaque",
                         L"-Channel", L"preview", L"-Version", L"0.1.0", L"-Json", L"-NoModifyPath"});
    expect(L"upgrade", {L"--index", L"local.cx", L"--index-sha256", L"opaque", L"--archive", L"local.zip"},
                       {L"-Index", L"local.cx", L"-IndexSha256", L"opaque", L"-Archive", L"local.zip"});
    expect(L"upgrade", {L"--rollback", L"--json"}, {L"-Rollback", L"-Json"});
    expect(L"uninstall", {L"--purge", L"--uninstall", L"--json"}, {L"-Uninstall", L"-Purge", L"-Json"});
    expect(L"upgrade", {L"--uninstall", L"--purge"}, {L"-Uninstall", L"-Purge"});
    // Value tokens are opaque: the selector never expands or reinterprets them.
    expect(L"upgrade", {L"--from", L"--purge"}, {L"-From", L"--purge"});
    auto rejects = [&](std::wstring_view action, const Args &input, const char *message) {
        bool rejected = false;
        try { (void)windows_install_args(prefix, action, input); }
        catch (const std::invalid_argument &e) {
            assert(std::string(e.what()) == message);
            rejected = true;
        }
        assert(rejected);
    };
    rejects(L"upgrade", {L"--purge"}, "--purge requires uninstall");
    rejects(L"upgrade", {L"--purge", L"--rollback"}, "--purge requires uninstall");
    rejects(L"uninstall", {L"--rollback"}, "choose rollback or uninstall");
    rejects(L"upgrade", {L"--uninstall", L"--rollback"}, "choose rollback or uninstall");
    rejects(L"upgrade", {L"--archive"}, "missing installer option value");
    rejects(L"upgrade", {L"--unknown"}, "unsupported installer option");
    rejects(L"publish", {}, "invalid installer action or prefix");
    bool structured = false;
    try { (void)windows_install_args(prefix, L"uninstall", {L"--rollback", L"--json"}); }
    catch (const cx::installer::WindowsInstallError &e) {
        assert(e.json);
        assert(e.report() == R"({"format":"cx-error/1","schema":1,"ok":false,"status":"failed","command":"install","exitCode":1,"error":{"code":"arguments","message":"choose rollback or uninstall"},"diagnostics":[]})");
        structured = true;
    }
    assert(structured);
}
