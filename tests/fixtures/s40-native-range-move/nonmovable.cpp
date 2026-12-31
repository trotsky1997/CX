// SPDX-License-Identifier: Apache-2.0
#include <algorithm>
struct Blocked{int value;Blocked& operator=(const Blocked&)=delete;Blocked& operator=(Blocked&&)=delete;};
int main(){Blocked a[1]{},b[1]{};std::move(a,a+1,b);return 0;}
