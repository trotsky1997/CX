// SPDX-License-Identifier: Apache-2.0
#include "native_ordinary_archive.hpp"
#include <iostream>

int main(int argc,char** argv) {
    if(argc<2)return 2;
    try {
        cx::Strings objects;
        for(int i=2;i<argc;++i)objects.emplace_back(argv[i]);
        cx::native_ordinary_archive(objects,cx::path(argv[1]));
        return 0;
    } catch(const cx::internal::Failure& error) {
        std::cerr<<error.what()<<"\n";
        return 1;
    }
}
