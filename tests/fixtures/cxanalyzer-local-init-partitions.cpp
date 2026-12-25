// SPDX-License-Identifier: Apache-2.0
extern "C" int numeric(int) noexcept;
extern "C" void expose(int*) noexcept;
extern "C" int clean_locals(int selector) {
    int value=3;
    int other=4;
    if(selector) value=7;
    other=numeric(other);
    return value+other;
}
extern "C" int unknown_local() {
    int value=3;
    expose(&value);
    return value;
}
