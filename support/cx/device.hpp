#pragma once
#include <fstream>
#include <string>
#if defined(_WIN32) && defined(__x86_64__)
#include <cpuid.h>
#endif

namespace cx::detail {
// Runtime dispatch compares only the CPU model and advertised instruction set.
// Ignore serial numbers, current frequencies, kernel hostnames and process IDs.
inline std::string cpu_class() {
#if defined(_WIN32) && defined(__x86_64__)
    unsigned a, b, c, d;
    if (!__get_cpuid(0, &a, &b, &c, &d))
        return {};
    std::string result = "x86_64";
    auto append = [&](unsigned value) { result += "." + std::to_string(value); };
    append(b);
    append(d);
    append(c);
    if (!__get_cpuid(1, &a, &b, &c, &d))
        return {};
    append(a);
    append(c);
    append(d); // EBX contains the processor-local APIC ID.
    if (c & (1u << 27)) {
        unsigned low, high;
        __asm__ volatile("xgetbv" : "=a"(low), "=d"(high) : "c"(0));
        append(low);
        append(high);
    }
    if (__get_cpuid_count(7, 0, &a, &b, &c, &d)) {
        append(b);
        append(c);
        append(d);
    }
    if (__get_cpuid(0x80000001, &a, &b, &c, &d)) {
        append(c);
        append(d);
    }
    return result;
#elif defined(_WIN32)
    return {};
#else
    std::ifstream cpu("/proc/cpuinfo");
    std::string line, result;
    bool feature_list = false;
    while (std::getline(cpu, line)) {
        if (line.empty())
            break;
        auto pos = line.find(':');
        if (pos == std::string::npos)
            continue;
        auto field = line.substr(0, pos);
        field.erase(field.find_last_not_of(" \t") + 1);
        if (field == "model name" || field == "vendor_id" || field == "cpu family" ||
            field == "CPU implementer" || field == "CPU part" || field == "CPU architecture" ||
            field == "Features" || field == "flags") {
            result += field + line.substr(pos) + "\n";
            if (field == "flags" || field == "Features")
                feature_list = true;
        }
    }
    return feature_list ? result : std::string{};
#endif
}
} // namespace cx::detail
