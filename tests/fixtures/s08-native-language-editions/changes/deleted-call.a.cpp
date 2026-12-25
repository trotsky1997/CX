// SPDX-License-Identifier: Apache-2.0
int select(unsigned int value) = delete("choose signed input");
int select(int value) { return value; }
int auxiliary() {
    return select(11u);
}
