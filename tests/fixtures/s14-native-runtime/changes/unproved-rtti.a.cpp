// SPDX-License-Identifier: Apache-2.0
struct Base { virtual int value() { return 17; } };
struct Derived : Base { int value() override { return 11; } };
int auxiliary() {
    Derived object;
    Base* base = &object;
    Derived* matched = dynamic_cast<Derived*>(base);
    if (matched == nullptr) return 1;
    return matched->value();
}
