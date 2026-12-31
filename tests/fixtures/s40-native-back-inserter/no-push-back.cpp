// SPDX-License-Identifier: Apache-2.0
#include <iterator>
struct Missing { using value_type=int; };
int main(){Missing owner;auto out=std::back_inserter(owner);*out=1;return 0;}
