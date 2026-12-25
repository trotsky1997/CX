// SPDX-License-Identifier: Apache-2.0
struct Chunk { unsigned long long a,b,c,d; };
struct Pair { Chunk first,second; };
extern "C" unsigned long long distinct_slots(const Chunk* p) {
    Chunk first=*p;
    Chunk second=first;
    return second.a;
}
extern "C" unsigned long long exact_fields(const Chunk* p) {
    Pair local;
    local.first=*p;
    local.second=local.first;
    return local.second.a;
}
extern "C" unsigned long long dynamic_field(const Chunk* p,unsigned i) {
    struct Holder { Chunk fixed,array[2]; };
    Holder local;
    local.fixed=*p;
    local.array[i&1u]=local.fixed;
    return local.array[i&1u].a;
}
