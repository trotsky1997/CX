// SPDX-License-Identifier: Apache-2.0
struct Chunk { unsigned long long a,b,c,d; };
struct Triple { Chunk first,second,third; };
extern "C" unsigned long long nonadjacent_copy(const Chunk* p) {
    Triple local;
    local.first=*p;
    local.third=local.first;
    return local.third.a;
}
extern "C" unsigned long long self_copy(const Chunk* p) {
    Triple local;
    local.second=*p;
    local.second=local.second;
    return local.second.a;
}
extern "C" unsigned long long indexed_copy(const Chunk* p,unsigned i) {
    struct Holder { Chunk fixed,array[2]; };
    Holder local;
    local.fixed=*p;
    local.array[i&1u]=local.fixed;
    return local.array[i&1u].a;
}
