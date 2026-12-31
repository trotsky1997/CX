// SPDX-License-Identifier: Apache-2.0
#include <vector>
#include <utility>
#include <cstddef>

struct Forward;
using Inert=std::vector<Forward>;
static_assert(sizeof(Inert)==3*sizeof(void*)); // no callable member
static_assert(alignof(Inert)==alignof(void*));
struct Forward {int value;};

struct Counts {int made,copied,moved,destroyed,live;};
struct Node {
    int value;
    std::vector<Node> children;
    Counts* work;
    Node(int,Counts*) noexcept;
    Node(const Node&);
    Node(Node&&) noexcept;
    ~Node() noexcept;
};
// All operation definitions occur only after the complete Node is known.
Node::Node(int v,Counts* c) noexcept:value(v),children(),work(c){
    ++work->made;++work->live;
}
Node::Node(const Node& x):value(x.value),children(x.children),work(x.work){
    ++work->copied;++work->live;
}
Node::Node(Node&& x) noexcept:value(x.value),children(std::move(x.children)),work(x.work){
    ++work->moved;++work->live;
}
Node::~Node() noexcept{++work->destroyed;--work->live;}

int main(){
    Inert ready;
    if(!ready.empty()||ready.size()!=0||ready.data()!=nullptr)return 1;
    ready.push_back(Forward{7});
    if(ready.size()!=1||ready[0].value!=7)return 2;
    Counts c{0,0,0,0,0};
    {
        Node root(100,&c);
        root.children.reserve(2);
        Node left(11,&c);
        left.children.push_back(Node(111,&c));
        root.children.push_back(std::move(left));
        if(!left.children.empty()||root.children[0].children[0].value!=111)return 3;
        root.children.push_back(Node(22,&c));
        root.children.push_back(Node(33,&c)); // true growth of populated owner
        if(root.children.size()!=3||root.children.capacity()<3||root.children[2].value!=33)return 4;

        Node copy(root); // nested complete element copies, no erased bytes
        if(copy.children.size()!=3||copy.children[0].children[0].value!=111)return 5;
        copy.children[0].children[0].value=112;
        if(root.children[0].children[0].value!=111)return 6;

        Node moved(std::move(copy));
        if(!copy.children.empty()||moved.children[0].children[0].value!=112)return 7;
        root.children.reserve(8);
        if(root.children.size()!=3||root.children.capacity()!=8||root.children[0].children[0].value!=111||
           root.children[1].value!=22||moved.children[2].value!=33)return 8;
        if(c.made!=5||c.copied!=5||c.moved!=10||c.destroyed!=8||c.live!=12)return 9;
    }
    if(c.made!=5||c.copied!=5||c.moved!=10||c.destroyed!=20||c.live!=0)return 10;

    // Independent packed bool specialization remains genuinely selected.
    std::vector<bool> bits(9,false);bits[8]=true;
    if(bits[0]||!bits[8]||bits.size()!=9)return 11;
    return 42;
}
