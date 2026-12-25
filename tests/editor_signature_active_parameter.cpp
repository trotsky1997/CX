// SPDX-License-Identifier: Apache-2.0
#include "editor_signature_active_parameter_fixture.hpp"
#include <cassert>
using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;

int main() {
    NativeSignatureActiveParameterFixture f;
    const auto legacy=f.query(false,2);
    const auto modern=f.query(true,2);
    assert(legacy["activeSignature"]==0&&legacy["activeParameter"]==0);
    assert(modern["activeSignature"]==0&&!modern.contains("activeParameter"));
    assert(modern["signatures"].size()==3);
    assert(modern["signatures"][0]["activeParameter"]==0);
    assert(modern["signatures"][1]["activeParameter"]==2);
    assert(!modern["signatures"][2].contains("activeParameter"));
    auto unchanged=modern;
    for (auto& signature : unchanged["signatures"]) signature.erase("activeParameter");
    unchanged["activeParameter"]=0;
    assert(unchanged==legacy&&f.query("true",2)==legacy);
    auto selected=legacy;
    selected["activeSignature"]=1;
    selected["activeParameter"]=2;
    const auto selected_modern=adapt_native_signature_active_parameters(selected,2,f.capabilities(true));
    assert(selected_modern["activeSignature"]==1&&selected_modern["signatures"][1]["activeParameter"]==2);
    assert(adapt_native_signature_active_parameters(nullptr,0,f.capabilities(true)).is_null());
}
