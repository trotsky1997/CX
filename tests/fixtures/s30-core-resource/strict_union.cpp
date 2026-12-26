// SPDX-License-Identifier: Apache-2.0
#include <cx/core/scalar_result_storage.hpp>
int exercise(bool choose) noexcept {
    cx::ScalarResultStorage r0{.value = 11};
    if (r0.value != 11) return 1;
    r0.error = 23;
    if (r0.error != 23) return 2;
    if (choose) { r0.value = 42; } else { r0.value = 17; }
    if (choose && r0.value != 42) return 3;
    if (!choose && r0.value != 17) return 4;
    cx::ScalarResultStorage r1{.value = 11};
    if (r1.value != 11) return 1;
    r1.error = 23;
    if (r1.error != 23) return 2;
    if (choose) { r1.value = 42; } else { r1.value = 17; }
    if (choose && r1.value != 42) return 3;
    if (!choose && r1.value != 17) return 4;
    cx::ScalarResultStorage r2{.value = 11};
    if (r2.value != 11) return 1;
    r2.error = 23;
    if (r2.error != 23) return 2;
    if (choose) { r2.value = 42; } else { r2.value = 17; }
    if (choose && r2.value != 42) return 3;
    if (!choose && r2.value != 17) return 4;
    cx::ScalarResultStorage r3{.value = 11};
    if (r3.value != 11) return 1;
    r3.error = 23;
    if (r3.error != 23) return 2;
    if (choose) { r3.value = 42; } else { r3.value = 17; }
    if (choose && r3.value != 42) return 3;
    if (!choose && r3.value != 17) return 4;
    cx::ScalarResultStorage r4{.value = 11};
    if (r4.value != 11) return 1;
    r4.error = 23;
    if (r4.error != 23) return 2;
    if (choose) { r4.value = 42; } else { r4.value = 17; }
    if (choose && r4.value != 42) return 3;
    if (!choose && r4.value != 17) return 4;
    cx::ScalarResultStorage r5{.value = 11};
    if (r5.value != 11) return 1;
    r5.error = 23;
    if (r5.error != 23) return 2;
    if (choose) { r5.value = 42; } else { r5.value = 17; }
    if (choose && r5.value != 42) return 3;
    if (!choose && r5.value != 17) return 4;
    cx::ScalarResultStorage r6{.value = 11};
    if (r6.value != 11) return 1;
    r6.error = 23;
    if (r6.error != 23) return 2;
    if (choose) { r6.value = 42; } else { r6.value = 17; }
    if (choose && r6.value != 42) return 3;
    if (!choose && r6.value != 17) return 4;
    cx::ScalarResultStorage r7{.value = 11};
    if (r7.value != 11) return 1;
    r7.error = 23;
    if (r7.error != 23) return 2;
    if (choose) { r7.value = 42; } else { r7.value = 17; }
    if (choose && r7.value != 42) return 3;
    if (!choose && r7.value != 17) return 4;
    cx::ScalarResultStorage r8{.value = 11};
    if (r8.value != 11) return 1;
    r8.error = 23;
    if (r8.error != 23) return 2;
    if (choose) { r8.value = 42; } else { r8.value = 17; }
    if (choose && r8.value != 42) return 3;
    if (!choose && r8.value != 17) return 4;
    cx::ScalarResultStorage r9{.value = 11};
    if (r9.value != 11) return 1;
    r9.error = 23;
    if (r9.error != 23) return 2;
    if (choose) { r9.value = 42; } else { r9.value = 17; }
    if (choose && r9.value != 42) return 3;
    if (!choose && r9.value != 17) return 4;
    cx::ScalarResultStorage r10{.value = 11};
    if (r10.value != 11) return 1;
    r10.error = 23;
    if (r10.error != 23) return 2;
    if (choose) { r10.value = 42; } else { r10.value = 17; }
    if (choose && r10.value != 42) return 3;
    if (!choose && r10.value != 17) return 4;
    cx::ScalarResultStorage r11{.value = 11};
    if (r11.value != 11) return 1;
    r11.error = 23;
    if (r11.error != 23) return 2;
    if (choose) { r11.value = 42; } else { r11.value = 17; }
    if (choose && r11.value != 42) return 3;
    if (!choose && r11.value != 17) return 4;
    cx::ScalarResultStorage r12{.value = 11};
    if (r12.value != 11) return 1;
    r12.error = 23;
    if (r12.error != 23) return 2;
    if (choose) { r12.value = 42; } else { r12.value = 17; }
    if (choose && r12.value != 42) return 3;
    if (!choose && r12.value != 17) return 4;
    cx::ScalarResultStorage r13{.value = 11};
    if (r13.value != 11) return 1;
    r13.error = 23;
    if (r13.error != 23) return 2;
    if (choose) { r13.value = 42; } else { r13.value = 17; }
    if (choose && r13.value != 42) return 3;
    if (!choose && r13.value != 17) return 4;
    cx::ScalarResultStorage r14{.value = 11};
    if (r14.value != 11) return 1;
    r14.error = 23;
    if (r14.error != 23) return 2;
    if (choose) { r14.value = 42; } else { r14.value = 17; }
    if (choose && r14.value != 42) return 3;
    if (!choose && r14.value != 17) return 4;
    cx::ScalarResultStorage r15{.value = 11};
    if (r15.value != 11) return 1;
    r15.error = 23;
    if (r15.error != 23) return 2;
    if (choose) { r15.value = 42; } else { r15.value = 17; }
    if (choose && r15.value != 42) return 3;
    if (!choose && r15.value != 17) return 4;
    cx::ScalarResultStorage r16{.value = 11};
    if (r16.value != 11) return 1;
    r16.error = 23;
    if (r16.error != 23) return 2;
    if (choose) { r16.value = 42; } else { r16.value = 17; }
    if (choose && r16.value != 42) return 3;
    if (!choose && r16.value != 17) return 4;
    cx::ScalarResultStorage r17{.value = 11};
    if (r17.value != 11) return 1;
    r17.error = 23;
    if (r17.error != 23) return 2;
    if (choose) { r17.value = 42; } else { r17.value = 17; }
    if (choose && r17.value != 42) return 3;
    if (!choose && r17.value != 17) return 4;
    cx::ScalarResultStorage r18{.value = 11};
    if (r18.value != 11) return 1;
    r18.error = 23;
    if (r18.error != 23) return 2;
    if (choose) { r18.value = 42; } else { r18.value = 17; }
    if (choose && r18.value != 42) return 3;
    if (!choose && r18.value != 17) return 4;
    cx::ScalarResultStorage r19{.value = 11};
    if (r19.value != 11) return 1;
    r19.error = 23;
    if (r19.error != 23) return 2;
    if (choose) { r19.value = 42; } else { r19.value = 17; }
    if (choose && r19.value != 42) return 3;
    if (!choose && r19.value != 17) return 4;
    cx::ScalarResultStorage r20{.value = 11};
    if (r20.value != 11) return 1;
    r20.error = 23;
    if (r20.error != 23) return 2;
    if (choose) { r20.value = 42; } else { r20.value = 17; }
    if (choose && r20.value != 42) return 3;
    if (!choose && r20.value != 17) return 4;
    cx::ScalarResultStorage r21{.value = 11};
    if (r21.value != 11) return 1;
    r21.error = 23;
    if (r21.error != 23) return 2;
    if (choose) { r21.value = 42; } else { r21.value = 17; }
    if (choose && r21.value != 42) return 3;
    if (!choose && r21.value != 17) return 4;
    cx::ScalarResultStorage r22{.value = 11};
    if (r22.value != 11) return 1;
    r22.error = 23;
    if (r22.error != 23) return 2;
    if (choose) { r22.value = 42; } else { r22.value = 17; }
    if (choose && r22.value != 42) return 3;
    if (!choose && r22.value != 17) return 4;
    cx::ScalarResultStorage r23{.value = 11};
    if (r23.value != 11) return 1;
    r23.error = 23;
    if (r23.error != 23) return 2;
    if (choose) { r23.value = 42; } else { r23.value = 17; }
    if (choose && r23.value != 42) return 3;
    if (!choose && r23.value != 17) return 4;
    cx::ScalarResultStorage r24{.value = 11};
    if (r24.value != 11) return 1;
    r24.error = 23;
    if (r24.error != 23) return 2;
    if (choose) { r24.value = 42; } else { r24.value = 17; }
    if (choose && r24.value != 42) return 3;
    if (!choose && r24.value != 17) return 4;
    cx::ScalarResultStorage r25{.value = 11};
    if (r25.value != 11) return 1;
    r25.error = 23;
    if (r25.error != 23) return 2;
    if (choose) { r25.value = 42; } else { r25.value = 17; }
    if (choose && r25.value != 42) return 3;
    if (!choose && r25.value != 17) return 4;
    cx::ScalarResultStorage r26{.value = 11};
    if (r26.value != 11) return 1;
    r26.error = 23;
    if (r26.error != 23) return 2;
    if (choose) { r26.value = 42; } else { r26.value = 17; }
    if (choose && r26.value != 42) return 3;
    if (!choose && r26.value != 17) return 4;
    cx::ScalarResultStorage r27{.value = 11};
    if (r27.value != 11) return 1;
    r27.error = 23;
    if (r27.error != 23) return 2;
    if (choose) { r27.value = 42; } else { r27.value = 17; }
    if (choose && r27.value != 42) return 3;
    if (!choose && r27.value != 17) return 4;
    cx::ScalarResultStorage r28{.value = 11};
    if (r28.value != 11) return 1;
    r28.error = 23;
    if (r28.error != 23) return 2;
    if (choose) { r28.value = 42; } else { r28.value = 17; }
    if (choose && r28.value != 42) return 3;
    if (!choose && r28.value != 17) return 4;
    cx::ScalarResultStorage r29{.value = 11};
    if (r29.value != 11) return 1;
    r29.error = 23;
    if (r29.error != 23) return 2;
    if (choose) { r29.value = 42; } else { r29.value = 17; }
    if (choose && r29.value != 42) return 3;
    if (!choose && r29.value != 17) return 4;
    cx::ScalarResultStorage r30{.value = 11};
    if (r30.value != 11) return 1;
    r30.error = 23;
    if (r30.error != 23) return 2;
    if (choose) { r30.value = 42; } else { r30.value = 17; }
    if (choose && r30.value != 42) return 3;
    if (!choose && r30.value != 17) return 4;
    cx::ScalarResultStorage r31{.value = 11};
    if (r31.value != 11) return 1;
    r31.error = 23;
    if (r31.error != 23) return 2;
    if (choose) { r31.value = 42; } else { r31.value = 17; }
    if (choose && r31.value != 42) return 3;
    if (!choose && r31.value != 17) return 4;
    return 42;
}
int main() { return exercise(true); }
