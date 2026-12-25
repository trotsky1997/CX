// SPDX-License-Identifier: Apache-2.0
int stored=7;
extern "C" int* return_parameter(int* p) {return p;}
extern "C" int* return_global() {return &stored;}
extern "C" int read_local(int x) {
    int value=x;
    int* p=&value;
    return *p;
}
extern "C" int scalar_only() {return 7;}
