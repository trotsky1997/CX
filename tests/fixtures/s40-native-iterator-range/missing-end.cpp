// SPDX-License-Identifier: Apache-2.0
#include "adapter.hpp"
struct Incomplete {
    const char* begin() const { return nullptr; }
};
int main(){Incomplete a;auto x=selected_probe::container_adapter(a);return x.empty()?0:1;}
