// SPDX-License-Identifier: Apache-2.0
extern "C" int choose_count(const int& input) noexcept;
int main() {
    int owner = 42;
    return choose_count(owner);
}
