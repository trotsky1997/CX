// SPDX-License-Identifier: Apache-2.0
int* saved_address[2];
extern "C" void store_global(unsigned index) {
    int local=1;
    saved_address[index&1u]=&local;
}
extern "C" void store_unknown(int** destination) {
    int local=2;
    *destination=&local;
}
extern "C" int no_store() {
    int local=3;
    return local;
}
