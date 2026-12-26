// Actual CXC device observation helper; no alternate parser.
#include "device_counter.h"

static bool check(const char* bytes, unsigned count, const char* key, bool accepted, unsigned long long expected)
{
    const std::string line(bytes,count);
    unsigned long long value=91;
    const bool actual=cxc::support::device_counter(line,key,value);
    return actual==accepted && value==expected;
}
int main()
{
    if (!check(" cpu=0",6u," cpu=",true,0ull)) return 1;
    if (!check(" cpu=1",6u," cpu=",true,1ull)) return 2;
    if (!check(" cpu=42",7u," cpu=",true,42ull)) return 3;
    if (!check(" cpu=00042",10u," cpu=",true,42ull)) return 4;
    if (!check(" cpu=18446744073709551615",25u," cpu=",true,18446744073709551615ull)) return 5;
    if (!check(" cpu=18446744073709551614",25u," cpu=",true,18446744073709551614ull)) return 6;
    if (!check(" cpu=1844674407370955161",24u," cpu=",true,1844674407370955161ull)) return 7;
    if (!check(" cpu=18446744073709551610",25u," cpu=",true,18446744073709551610ull)) return 8;
    if (!check(" prefix cpu=42 gpu=7",20u," cpu=",true,42ull)) return 9;
    if (!check(" cpu=42\r",8u," cpu=",true,42ull)) return 10;
    if (!check(" cpu=7 cpu=42",13u," cpu=",true,7ull)) return 11;
    if (!check(" cpu=00018446744073709551615",28u," cpu=",true,18446744073709551615ull)) return 12;
    if (!check(" cpu=18446744073709551616",25u," cpu=",false,1844674407370955161ull)) return 13;
    if (!check(" cpu=184467440737095516150",26u," cpu=",false,18446744073709551615ull)) return 14;
    if (!check(" cpu=9999999999999999999999999",30u," cpu=",false,9999999999999999999ull)) return 15;
    if (!check(" cpu=42x",8u," cpu=",false,42ull)) return 16;
    if (!check(" cpu=42\n",8u," cpu=",false,42ull)) return 17;
    if (!check(" cpu=-1",7u," cpu=",false,0ull)) return 18;
    if (!check(" cpu=+1",7u," cpu=",false,0ull)) return 19;
    if (!check(" gpu=42",7u," cpu=",false,91ull)) return 20;
    if (!check(" cpu=",5u," cpu=",false,0ull)) return 21;
    if (!check(" cpu= ",6u," cpu=",false,0ull)) return 22;
    if (!check(" cpu=42\0",8u," cpu=",false,42ull)) return 23;
    if (!check(" cpu=0x2a",9u," cpu=",false,0ull)) return 24;
    return 42;
}
