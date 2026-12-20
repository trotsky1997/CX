// SPDX-License-Identifier: Apache-2.0
import aurora.math;
static_assert(aurora::blend(16, 240, 0) == 16);
static_assert(aurora::blend(16, 240, 255) == 240);

int main() { return aurora::blend(16, 240, 128) == 128 ? 0 : 1; }
