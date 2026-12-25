#include "../src/editor_document_highlights.hpp"
#include <cassert>
int main() {
    using namespace cx; using namespace cx::editor;
    const string uri="file:///sample.cpp",text="int a; a = a;";
    auto range=[&](int a,int b){return Json{{"start",offset_position(text,a)},{"end",offset_position(text,b)}};};
    SymbolIdentity symbol{"cxc","a"};
    std::vector<HighlightOccurrence> occurrences{
        {{symbol,uri,range(4,5),7},1},{{symbol,uri,range(7,8),7},3},{{symbol,uri,range(11,12),7},2},
        { {{"cxc","other"},uri,range(0,3),7},1 },{{symbol,uri,range(0,3),6},3}
    };
    auto result=document_highlights(uri,text,7,offset_position(text,7),occurrences);
    assert(result.size()==3&&result[1]["kind"]==3&&result[2]["kind"]==2);
    assert(document_highlights(uri,text,6,offset_position(text,7),occurrences).empty());
    occurrences.push_back({{symbol,uri,range(7,8),7},99});
    occurrences.push_back({{{"cxc","invalid-peer"},uri,range(7,8),7},0});
    occurrences.push_back({{symbol,uri,range(0,3),7},-1});
    // Malformed peer cannot create ambiguity or alter valid highlight kinds.
    assert(document_highlights(uri,text,7,offset_position(text,7),occurrences) == result);
    assert(document_highlights(uri,text,7,offset_position(text,7),
        {{{symbol,uri,range(7,8),7},99}}).empty());
}
