// SPDX-License-Identifier: Apache-2.0
#include "editor_include_graph.hpp"
#include <stdexcept>
using namespace cx;
using namespace cx::editor;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main(){
    const string main="file:///fixture/main.cpp",a="file:///fixture/a.hpp",b="file:///fixture/b.hpp";
    const auto source=[&](const string& newline){
        return "#include \"a.hpp\""+newline+"#include \"b.hpp\""+newline+
               "// comment"+newline+"const auto raw=R\"x("+newline+
               "#include \"fake.hpp\""+newline+")x\";"+newline+
               "#define CONT \\"+newline+"#include \"fake.hpp\""+newline+
               "#include \"a.hpp\""+newline;
    };
    for(const string newline:{"\n","\r\n","\r"}){
        const Json docs={{main,{{"path","/fixture/main.cpp"},{"text",source(newline)}}},
            {a,{{"path","/fixture/a.hpp"},{"text",""}}},{b,{{"path","/fixture/b.hpp"},{"text",""}}}};
        const auto graph=editor_include_graph(docs,Json::array());
        require(graph.at("edges").size()==3&&graph.at("unresolved").empty(),"physical line boundaries lost or fake directive resolved");
        require(graph.at("compilerDependencies")==false,"lexical candidate claimed compiler dependency");
        const auto& edges=graph.at("edges");
        require(edges[0]["to"]==a && edges[1]["to"]==b && edges[2]["to"]==a,"include target order changed");
        require(edges[0]["range"]["start"]["line"]==0 && edges[1]["range"]["start"]["line"]==1 &&
            edges[2]["range"]["start"]["line"]==8,"directive coordinates differ");
    }
    const string module="file:///fixture/actual.cppm";
    const string ordinary="file:///fixture/importer.cpp";
    const Json docs={
        {main,{{"path","/fixture/main.cpp"},{"text",
            "#define IMPORT import actual.module;\n#define DECL export module fake.module;\n"
            "#define CONT \\\nimport actual.module;\nimport actual.module;\n"
            "export \\\nimport actual.module;\n"}}},
        {module,{{"path","/fixture/actual.cppm"},{"text","export module actual.module;\n"}}},
        {ordinary,{{"path","/fixture/importer.cpp"},{"text","import fake.module;\n"}}}
    };
    const auto graph=editor_include_graph(docs,Json::array());
    require(graph["edges"].size()==2 && graph["edges"][0]["from"]==main &&
        graph["edges"][0]["to"]==module && graph["edges"][0]["range"]["start"]["line"]==4,
        "macro directive import leaked as source-level edge");
    require(graph["edges"][1]["to"]==module&&graph["edges"][1]["range"]["start"]["line"]==6,
        "ordinary non-directive continuation import changed");
    require(graph["unresolved"].size()==1 && graph["unresolved"][0]["spelling"]=="fake.module",
        "macro directive declaration fabricated module candidate");
    require(graph["compilerDependencies"]==false,"lexical source graph claimed compiler dependencies");
    const string decorated="# /* comment */ include /* docs */ \"a.hpp\"\r\n"
        "#include/**/\"b.hpp\"\r\n"
        "#include // stranded \"fake.hpp\"\r\n"
        "#include /* fake \"absent.hpp\"\r\n */\r\n"
        "#include_extra /* ignored */ \"fake.hpp\"\r\n";
    const Json comments={{main,{{"path","/fixture/main.cpp"},{"text",decorated}}},
        {a,{{"path","/fixture/a.hpp"},{"text",""}}},{b,{{"path","/fixture/b.hpp"},{"text",""}}}};
    const auto comment_graph=editor_include_graph(comments,Json::array());
    require(comment_graph["edges"].size()==2&&comment_graph["unresolved"].empty(),"literal include with comment separator missing or incomplete note claimed");
    const auto& ce=comment_graph["edges"];
    require(ce[0]["to"]==a&&ce[1]["to"]==b,"decorated includes resolved wrong target");
    require(ce[0]["range"]["start"]==Json({{"line",0},{"character",35}}) &&
        ce[0]["range"]["end"]==Json({{"line",0},{"character",42}}) &&
        ce[1]["range"]["start"]==Json({{"line",1},{"character",12}}),
        "comment-separated include token coordinates wrong");
    const string alternate="file:///fixture/alternate.hpp",fallback="file:///fallback/a.hpp";
    Json conflict={{main,{{"path","/fixture/main.cpp"},{"text","#include \"a.hpp\"\n#include \"b.hpp\"\n"}}},
        {a,{{"path","/fixture/a.hpp"},{"text","first"}}},
        {alternate,{{"path","/fixture/./a.hpp"},{"text","second"}}},
        {fallback,{{"path","/fallback/a.hpp"},{"text","third"}}},
        {b,{{"path","/fixture/b.hpp"},{"text",""}}}};
    const auto paths=Json::array({"/fallback"});
    auto ambiguous=editor_include_graph(conflict,paths);
    require(ambiguous["edges"].size()==1&&ambiguous["edges"][0]["to"]==b&&
        ambiguous["unresolved"].size()==1&&ambiguous["unresolved"][0]["spelling"]=="a.hpp",
        "ambiguous earlier lexical path arbitrarily selected or fell through");
    require(ambiguous["dependents"][a].empty()&&ambiguous["dependents"][alternate].empty()&&
        ambiguous["dependents"][fallback].empty(),"ambiguous candidate produced reverse relationship");
    conflict.erase(alternate);
    auto unique=editor_include_graph(conflict,paths);
    require(unique["edges"].size()==2&&unique["edges"][0]["to"]==a,"unique earlier candidate lost");
    conflict.erase(a);
    auto later=editor_include_graph(conflict,paths);
    require(later["edges"].size()==2&&later["edges"][0]["to"]==fallback,"missing earlier candidate no longer searches later directory");
    // The existing lexical exact-URI fallback must also avoid choosing
    // between two supplied observations of the same canonical URI.
    const string alias="file://localhost/fixture/a.hpp";
    Json uri_docs={{main,{{"path","/fixture/main.cpp"},{"text","#include \"file:///fixture/a.hpp\"\n"}}},
        {a,{{"path","/unmatched/a.hpp"},{"text","first"}}},
        {alias,{{"path","/different/a.hpp"},{"text","second"}}}};
    auto uri_ambiguous=editor_include_graph(uri_docs,Json::array());
    require(uri_ambiguous["edges"].empty()&&uri_ambiguous["unresolved"].size()==1,"duplicate canonical exact-URI candidate selected");
    uri_docs.erase(alias);
    auto uri_unique=editor_include_graph(uri_docs,Json::array());
    require(uri_unique["edges"].size()==1&&uri_unique["edges"][0]["to"]==a,"unique exact-URI candidate lost");
    const string app="file:///fixture/app.cppm",part="file:///fixture/app-part.cppm",other_module="file:///fixture/other-part.cppm";
    Json modules={{app,{{"path","/fixture/app.cppm"},{"text","module;\nexport module app;\nimport :part;\nmodule :private;\n"}}},
        {part,{{"path","/fixture/app-part.cppm"},{"text","export module app:part;\n"}}},
        {other_module,{{"path","/fixture/other-part.cppm"},{"text","export module other:part;\n"}}}};
    auto module_graph=editor_include_graph(modules,Json::array());
    require(module_graph["edges"].size()==1&&module_graph["edges"][0]["from"]==app&&
        module_graph["edges"][0]["to"]==part&&module_graph["unresolved"].empty(),
        "private fragment replaced named relative partition context");
    require(module_graph["compilerDependencies"]==false,"lexical module candidate claimed compiler graph");
    modules[app]["text"]="export module app;\nmodule other;\nimport :part;\n";
    module_graph=editor_include_graph(modules,Json::array());
    require(module_graph["edges"].empty()&&module_graph["unresolved"].size()==1&&
        module_graph["unresolved"][0]["spelling"]==":part","multiple named declarations chose a partition context");
    const string import_source="file:///fixture/comment-import.cpp";
    const string named="file:///fixture/comment-module.cppm";
    const Json comment_imports={
        {import_source,{{"path","/fixture/comment-import.cpp"},{"text",
            "import /* note */ \"a.hpp\" /* end */;\r\n"
            "export import /* note */ decorated.name /* end */;\r\n"
            "import // \"fake.hpp\";\r\n"
            "import /* unresolved \"fake.hpp\";\r\n */\r\n"
            "module /* not a header */ \"a.hpp\";\r\n"}}},
        {named,{{"path","/fixture/comment-module.cppm"},{"text","export module /* note */ decorated.name /* end */;\n"}}},
        {a,{{"path","/fixture/a.hpp"},{"text",""}}}
    };
    auto comment_import_graph=editor_include_graph(comment_imports,Json::array());
    require(comment_import_graph["edges"].size()==2&&comment_import_graph["unresolved"].empty(),"comment-separated header/module imports missing or fake edges");
    require(comment_import_graph["edges"][0]["kind"]=="header-import"&&comment_import_graph["edges"][0]["to"]==a&&
        comment_import_graph["edges"][1]["kind"]=="module-import"&&comment_import_graph["edges"][1]["to"]==named,
        "decorated import target kind changed");
    require(comment_import_graph["edges"][0]["range"]["start"]==Json({{"line",0},{"character",0}})&&
        comment_import_graph["edges"][0]["range"]["end"]==Json({{"line",0},{"character",36}}),
        "decorated header statement range changed");
    for(const string newline:{"\n","\r\n","\r"}) {
        const string spliced="// comment "+string("\\")+newline+
            "import actual.module; "+string("\\")+newline+
            "export module fake.module;"+newline+
            "import actual.module;"+newline;
        const Json splice_docs={{main,{{"path","/fixture/main.cpp"},{"text",spliced}}},
            {module,{{"path","/fixture/actual.cppm"},{"text","export module actual.module;\n"}}},
            {ordinary,{{"path","/fixture/importer.cpp"},{"text","import fake.module;\n"}}}};
        const auto splice_graph=editor_include_graph(splice_docs,Json::array());
        require(splice_graph["edges"].size()==1&&splice_graph["edges"][0]["to"]==module&&
            splice_graph["edges"][0]["range"]["start"]["line"]==3,"spliced line-comment import leaked or subsequent real import lost");
        require(splice_graph["unresolved"].size()==1&&splice_graph["unresolved"][0]["spelling"]=="fake.module",
            "spliced line-comment module declaration fabricated candidate");
    }
}
