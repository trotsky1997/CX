// SPDX-License-Identifier: Apache-2.0
#include "../src/cli_manifest_path.hpp"
#include <cassert>
#include <fstream>

int main(int argc,char **argv) {
    using namespace cx;
    using namespace cx::cli;
    assert(argc==2);
    const Path start=fs::current_path();
    auto fixture=fs::canonical(cx::path(argv[1]));
    std::ofstream(fixture/"cx.toml") << "[package]\nname='selected'\n";
    std::ofstream(fixture/"other.toml") << "not a primary manifest\n";
    for (Strings tokens : std::initializer_list<Strings>{
        {"cx","--manifest-path","project/cx.toml","-C","base","--json","project","metadata","--","--manifest-path","child"},
        {"cx","-Cbase","--json","--manifest-path=project/cx.toml","project","metadata","--","--manifest-path","child"}}) {
        std::optional<string> selected;
        assert(take_directory(tokens,&selected)=="base");
        assert(selected=="project/cx.toml");
        assert((tokens==Strings{"cx","--json","project","metadata","--","--manifest-path","child"}));
    }
    for (Strings tokens : std::initializer_list<Strings>{
        {"cx","run","--manifest-path","child"},
        {"cx","run","--","--manifest-path","child"},
        {"cx","--","--manifest-path","child"}}) {
        const auto before=tokens;
        std::optional<string> selected;
        assert(!take_directory(tokens,&selected) && !selected && tokens==before);
    }
    for (Strings tokens : std::initializer_list<Strings>{
        {"cx","--manifest-path"},
        {"cx","--manifest-path","--json"},
        {"cx","--manifest-path="},
        {"cx","--manifest-path=x","--manifest-path=y"}}) {
        std::optional<string> selected;
        try { take_directory(tokens,&selected); assert(false); }
        catch (const Invalid &e) { assert(e.status==114); }
    }
    assert(manifest_directory(u8(fixture/"cx.toml"))==fixture);
    assert(fs::current_path()==start);
    for (const Path &bad : {fixture,fixture/"other.toml",fixture/"absent"/"cx.toml"}) {
        try { manifest_directory(u8(bad)); assert(false); }
        catch (const internal::Failure &e) { assert(e.code=="manifest-path"); }
    }
    assert(manifest_path_supported("config") && manifest_path_supported("metadata"));
    assert(!manifest_path_supported("run") && !manifest_path_supported("build"));
    assert(manifest_path_manifest()["supportedPaths"].size()==2);
}
