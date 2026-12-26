// SPDX-License-Identifier: Apache-2.0
extern "C" int archive_bridge(int input);
int main() {
    int selected = archive_bridge(7);
    int other = archive_bridge(8);
    if (selected != 42) return 1;
    if (other != 17) return 2;
    return selected;
}
