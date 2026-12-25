// SPDX-License-Identifier: Apache-2.0
struct Chunk { unsigned long long a,b,c,d; };
extern "C" unsigned long long copy_and_zero(const Chunk* p) {
    unsigned long long zero[4]{};
    Chunk source=*p;
    Chunk destination=source;
    return zero[0]+destination.a;
}
extern "C" unsigned long long scalar(unsigned long long value) {
    return value+1;
}
