// SPDX-License-Identifier: Apache-2.0
#include "native_cxc_edition.hpp"
int main(){std::vector<std::string> args{"-std=c++29"};auto edition=cx::native_edition_argument(args);return edition?*edition:1;}
