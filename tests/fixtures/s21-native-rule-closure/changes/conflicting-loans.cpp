// SPDX-License-Identifier: Apache-2.0
int main() {
    int owner = 7;
    int& first = owner;
    int& second = owner;
    return first;
}
