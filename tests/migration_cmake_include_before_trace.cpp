// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    Scope scope; scope.dir=path("fixture");
    std::map<string,Model> models;
    Model local, foreign; local.dir=scope.dir; foreign.dir=scope.dir/path("child");
    models.emplace("local",local); models.emplace("foreign",foreign);
    const Location first{"CMakeLists.txt",11,3}, second{"CMakeLists.txt",14,5}, third{"CMakeLists.txt",18,2};
    apply_directory_includes(scope,models,{"first"},first);
    scope.put("CMAKE_INCLUDE_DIRECTORIES_BEFORE","ON");
    apply_directory_includes(scope,models,{"winner","second"},second);
    apply_directory_includes(scope,models,{"AFTER","tail"},third);
    // The same production Piece records feed lowering and preserve each
    // command's relative source directory and actual origin coordinates.
    const auto verify=[&](const Properties& props) {
        const auto& rows=props.get("INCLUDE_DIRECTORIES");
        assert(rows.size()==4);
        const Strings expected={"winner","second","first","tail"};
        const Location origins[]={second,second,first,third};
        for(size_t i=0;i<rows.size();++i) {
            assert(rows[i].value==expected[i]);
            assert(rows[i].at.data()==origins[i].data());
            assert(rows[i].dir==scope.dir);
        }
    };
    verify(scope.defaults);
    verify(models.at("local").own);
    assert(models.at("foreign").own.get("INCLUDE_DIRECTORIES").empty());
}
