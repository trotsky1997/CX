#include "../src/editor_signature_from_facts.hpp"
#include <cassert>
int main() {
    using namespace cx;
    using namespace cx::editor;
    const string source="sum(1,2)";
    Json type={{"provider","cxc"},{"typeKindName","function"},{"elementSpelling","int"},
        {"parameterSpellings",Json::array({"int","long"})},{"variadic",false}};
    Json range={{"start",offset_position(source,0)},{"end",offset_position(source,0)}};
    Json facts={{"types",Json::array({{{"range",range},{"declared",type}}})}};
    auto result=signature_from_facts(facts,source,0,"sum",1);
    assert(result["signatures"][0]["label"]=="int sum(int, long)");
    assert(result["activeParameter"]==1);
    assert(signature_from_facts(facts,source,2,"sum",1).is_null());
}
