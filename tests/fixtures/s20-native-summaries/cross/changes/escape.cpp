// SPDX-License-Identifier: Apache-2.0
const int& escape_count() noexcept {
    const int owner = 42;
    return owner;
}
int main() {
    return escape_count();
}
