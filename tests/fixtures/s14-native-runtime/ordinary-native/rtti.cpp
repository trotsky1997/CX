// SPDX-License-Identifier: Apache-2.0
struct Base {
    virtual int value() { return 17; }
};
struct Derived : Base {
    int stored = 42;
    int value() override { return stored; }
};
struct Other : Base {};
Derived* as_derived(Base* input) {
    return dynamic_cast<Derived*>(input);
}
int main() {
    Derived object;
    Other other;
    Base* first = &object;
    Base* second = &other;
    Derived* matched = as_derived(first);
    if (matched == nullptr) return 1;
    if (as_derived(second) != nullptr) return 2;
    if (matched->stored != 42) return 3;
    if (first->value() != 42) return 4;
    return matched->stored;
}
