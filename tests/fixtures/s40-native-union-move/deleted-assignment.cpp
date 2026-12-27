// SPDX-License-Identifier: Apache-2.0
#include <utility>
union Blocked {
    const unsigned long immutable;
    unsigned long other;
};
int main(){
    Blocked a{.immutable=1ul},b{.immutable=2ul};
    a=std::move(b);
    return 42;
}
