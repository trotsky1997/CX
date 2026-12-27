// SPDX-License-Identifier: Apache-2.0
#include <vector>
struct Node{int v;std::vector<Node> children;};
int main(){Node n{42,{}};return n.v;}
