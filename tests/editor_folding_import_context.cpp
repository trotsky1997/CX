// SPDX-License-Identifier: Apache-2.0
#include "editor_folding_ranges.hpp"
#include <stdexcept>
using namespace cx;
using namespace cx::editor;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
Json folds(const string& text) {
    Session s;
    s.documents["file:///fold.cpp"]={{"text",text},{"version",1}};
    return folding_ranges(s,{{"textDocument",{{"uri","file:///fold.cpp"},{"version",1}}}});
}
int main(){
    const auto plain=folds("int import;\nimport = 1;\nimport += 2;\nimport (3);\nimport /*comment*/ = 4;\n");
    require(plain.empty(),"ordinary contextual identifier statements folded as imports");
    const string mixed="import = 1;\nimport (3);\n\n"
        "import alpha;\nexport import beta;\nimport :part;\nimport <vector>;\nimport \"header.hpp\";\n"
        "import /* comment */ gamma;\nexport /*comment*/ import delta;\n";
    auto r=folds(mixed);
    require(r.size()==1&&r[0].at("kind")=="imports"&&r[0].at("startLine")==3&&r[0].at("endLine")==9,"genuine import-like lexical block lost");
    r=folds("#include <a>\n#include <b>\nint x;\nimport = 1;\nimport += 2;\n");
    require(r.size()==1&&r[0].at("kind")=="imports"&&r[0].at("startLine")==0&&r[0].at("endLine")==1,"include block behavior changed");
    for (const string line_end : {"\n", "\r\n", "\r"}) {
        const string macro = "  #define SUM(a,b) " + string(1,'\\') + line_end +
            "    ((a) +" + string(1,'\\') + line_end + "     (b))" + line_end +
            "#define SINGLE 1" + line_end;
        r=folds(macro);
        require(r.size()==1&&r[0]==Json({{"startLine",0},{"startCharacter",2},{"endLine",2},{"endCharacter",9}}),
            "continued macro fold lost or wrong extent");
    }
    r=folds("const auto raw=R\"tag(\n#define FAKE \\\nvalue\n)tag\";\n#define SINGLE 1\n");
    require(r.empty(),"raw literal or single-line definition folded");
    r=folds("/* one */ #include <a>\n/* two */ /* three */ #include <b>\n"
        "int x;\n/* note */ import alpha;\n/* other */ export import beta;\n");
    require(r.size()==2 && r[0].at("kind")=="imports" && r[0].at("startLine")==0 && r[0].at("endLine")==1 &&
            r[1].at("kind")=="imports" && r[1].at("startLine")==3 && r[1].at("endLine")==4,
        "leading comment header/module block not recognized");
    r=folds("/* import fake; */\n/* import other; */\n/* note */ import = 1;\n/* note */ import (3);\n");
    require(r.empty(),"leading-comment ordinary statements or comment text folded");
    r=folds("import/*note*/alpha;\nimport/*one*//*two*/<vector>;\n"
        "export/*note*/import/*note*/beta;\n");
    require(r.size()==1 && r[0].at("kind")=="imports" && r[0].at("startLine")==0 && r[0].at("endLine")==2,
        "adjacent comment import separator not recognized");
    r=folds("import/*note*/=1;\nimport/*note*/(3);\nimport/*note*/+=2;\nimport/*only*/;\n");
    require(r.empty(),"contextual ordinary import became an import fold");
}
