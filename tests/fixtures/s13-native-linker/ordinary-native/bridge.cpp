// SPDX-License-Identifier: Apache-2.0
extern "C" int archive_payload;
extern "C" int archive_bridge(int input) {
    if (input == 7) return archive_payload;
    return 17;
}
