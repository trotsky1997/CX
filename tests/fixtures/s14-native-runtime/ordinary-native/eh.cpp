// SPDX-License-Identifier: Apache-2.0
int destroyed = 0;
struct Guard {
    int code;
    Guard(int value) : code(value) {}
    ~Guard() { destroyed = destroyed * 10 + code; }
};
void inner_throw() {
    Guard first(1);
    Guard second(2);
    throw 42;
}
void outer_throw() {
    Guard outer(3);
    inner_throw();
}
int main() {
    int caught = 0;
    try {
        outer_throw();
        return 1;
    } catch (bool) {
        return 2;
    } catch (int value) {
        caught = value;
    }
    if (destroyed != 213) return 3;
    if (caught != 42) return 4;
    return caught;
}
