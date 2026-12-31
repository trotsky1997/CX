// SPDX-License-Identifier: Apache-2.0
#include "support/mark_once.h"
static bool namespace_seen = false;
int main() {
    if (mark_once(namespace_seen)) return 42;
    return 1;
}
