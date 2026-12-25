// SPDX-License-Identifier: Apache-2.0
consteval int immediate(int value) { return value; }
int auxiliary(int value) {
    return immediate(value);
}
