// SPDX-License-Identifier: Apache-2.0
#include "install_selector_plan.hpp"
#include <cassert>
#include <algorithm>
int main() {
    using namespace cx::installer;
    using Args=std::vector<std::wstring>;
    const std::wstring prefix=L"C:\\Space Directory\\CX";
    const auto distinct=windows_install_args(prefix,L"upgrade",{L"--from",L"asset",L"--archive",L"local.zip",L"--offline"});
    assert(std::count(distinct.begin(),distinct.end(),L"-From")==1);
    assert(std::count(distinct.begin(),distinct.end(),L"-Archive")==1);
    const auto opaque=windows_install_args(prefix,L"upgrade",{L"--from",L"--archive",L"--archive",L"real.zip"});
    assert(std::count(opaque.begin(),opaque.end(),L"-Archive")==1);
    auto rejects=[&](const Args &input,bool json) {
        bool rejected=false;
        try { (void)windows_install_args(prefix,L"upgrade",input); }
        catch(const WindowsInstallError &e) {
            assert(std::string(e.what())=="installer option may be specified only once");
            assert(e.json==json);
            if(json) assert(e.report().find(R"("code":"arguments")")!=std::string::npos);
            rejected=true;
        }
        assert(rejected);
    };
    for(const wchar_t *key : {L"--from",L"--record-sha256",L"--version",L"--channel",L"--index",L"--index-sha256",L"--archive"})
        rejects({key,L"value",key,L"other"},false);
    rejects({L"--archive",L"same.zip",L"--archive",L"same.zip",L"--json"},true);
    rejects({L"--json",L"--from",L"a",L"--from",L"b"},true);
}
