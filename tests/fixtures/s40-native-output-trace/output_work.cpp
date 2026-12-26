// SPDX-License-Identifier: Apache-2.0
#include <cx/native_output.hpp>

// Same concrete output path used by the current production adaptation;
// borrowed FILE objects remain owned by the caller.
static bool record(cx::native::OutputStream& out, unsigned int row,
                   long long signed_value, unsigned long long wide_value, bool flag) {
    out.text("{\"row\":").unsigned_decimal(row).text(",\"signed\":").signed_decimal(signed_value)
       .text(",\"unsigned\":").unsigned_decimal(wide_value).text(",\"flag\":").boolean(flag)
       .text(",\"kind\":\"native\"}").character('\n');
    return out.good();
}
static bool generate(FILE* a, FILE* b) {
    cx::native::OutputStream first(a);
    cx::native::OutputStream second(b);
    for (unsigned int i=0; i<16u; ++i) {
        if (!record(first, i, -static_cast<long long>(i), 4294967280ull+i, (i%2u)==0u)) return false;
        if (!record(second, i, (-9223372036854775807ll-1ll)+static_cast<long long>(i),
                    18446744073709551615ull-i, (i%2u)!=0u)) return false;
    }
    const char binary[4]={'X','\0','Y','\n'};
    first.write(binary,4u).write(nullptr,0u).flush();
    second.write(binary,4u).write(nullptr,0u).flush();
    if (!first.good() || !second.good()) return false;
    // Invalid nonzero null input is a sticky wrapper failure, not a FILE write.
    first.write(nullptr,1u);
    if (first.good() || first.status()!=cx::native::OutputStatus::invalid_input) return false;
    first.text("MUST_NOT_APPEAR").character('!').unsigned_decimal(42ull).flush();
    if (first.good() || first.status()!=cx::native::OutputStatus::invalid_input || !second.good()) return false;
    return true;
}
int main() {
    FILE* a=::fopen("output-a.bin","wbx");
    FILE* b=::fopen("output-b.bin","wbx");
    if (!a || !b) { if (a) ::fclose(a); if (b) ::fclose(b); return 1; }
    bool accepted=generate(a,b);
    // Both borrowed wrapper objects are now destroyed; the actual owning
    // FILEs must still accept caller-owned writes and close exactly once.
    if (::fwrite("owner-A\n",1u,8u,a)!=8u) accepted=false;
    if (::fwrite("owner-B\n",1u,8u,b)!=8u) accepted=false;
    int flush_a=::fflush(a), flush_b=::fflush(b);
    int close_a=::fclose(a), close_b=::fclose(b);
    if (flush_a!=0 || flush_b!=0 || close_a!=0 || close_b!=0) accepted=false;
    return accepted ? 42 : 2;
}
