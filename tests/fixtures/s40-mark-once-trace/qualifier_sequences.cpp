// SPDX-License-Identifier: Apache-2.0
#include "support/mark_once.h"

// Actual virtual-qualifier flag owner pairs, re-created for each sequence.
int main() {
    {
        bool final_seen = false;
        bool override_seen = false;
        if (mark_once(final_seen) != true) return 1;
        if (final_seen != true) return 1;
        if (override_seen != false) return 1;
        if (mark_once(override_seen) != true) return 1;
        if (override_seen != true) return 1;
        if (final_seen != true) return 1;
        if (mark_once(final_seen) != false) return 1;
        if (final_seen != true) return 1;
        if (override_seen != true) return 1;
        if (mark_once(override_seen) != false) return 1;
        if (override_seen != true) return 1;
        if (final_seen != true) return 1;
    }
    {
        bool final_seen = false;
        bool override_seen = false;
        if (mark_once(override_seen) != true) return 2;
        if (override_seen != true) return 2;
        if (final_seen != false) return 2;
        if (mark_once(final_seen) != true) return 2;
        if (final_seen != true) return 2;
        if (override_seen != true) return 2;
        if (mark_once(override_seen) != false) return 2;
        if (override_seen != true) return 2;
        if (final_seen != true) return 2;
        if (mark_once(final_seen) != false) return 2;
        if (final_seen != true) return 2;
        if (override_seen != true) return 2;
    }
    {
        bool final_seen = false;
        bool override_seen = false;
        if (mark_once(final_seen) != true) return 3;
        if (final_seen != true) return 3;
        if (override_seen != false) return 3;
        if (mark_once(final_seen) != false) return 3;
        if (final_seen != true) return 3;
        if (override_seen != false) return 3;
        if (mark_once(override_seen) != true) return 3;
        if (override_seen != true) return 3;
        if (final_seen != true) return 3;
        if (mark_once(override_seen) != false) return 3;
        if (override_seen != true) return 3;
        if (final_seen != true) return 3;
    }
    {
        bool final_seen = false;
        bool override_seen = false;
        if (mark_once(override_seen) != true) return 4;
        if (override_seen != true) return 4;
        if (final_seen != false) return 4;
        if (mark_once(override_seen) != false) return 4;
        if (override_seen != true) return 4;
        if (final_seen != false) return 4;
        if (mark_once(final_seen) != true) return 4;
        if (final_seen != true) return 4;
        if (override_seen != true) return 4;
        if (mark_once(final_seen) != false) return 4;
        if (final_seen != true) return 4;
        if (override_seen != true) return 4;
    }
    return 42;
}
