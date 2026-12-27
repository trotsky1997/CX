#include "boundary.hpp"
#include <iostream>
#include "runner.hpp"
#include "../support/cx/boundary.hpp"
#include <chrono>
#include <charconv>
#include <sstream>

namespace cx {
namespace {
const Json &interface_spec(const Node &node, const Options &o) {
    if (!node.cfg.contains("boundary") || !node.cfg.at("boundary").contains(o.label))
        fail("boundary", "select an interface in [boundary] in " + node.alias + "/cx.toml");
    return node.cfg.at("boundary").at(o.label);
}
string entrypoint(const Options &opt) { return "cx_" + opt.label + "_v1"; }
string public_header(const Json &spec, const Options &opt) {
    return "#pragma once\n#include <stdint.h>\n"
           "/* " +
           spec.at("inputFormat").get<string>() + " -> " + spec.at("outputFormat").get<string>() +
           ". Caller owns non-overlapping buffers until return.\n"
           "   Serialize calls. Cancellation is sampled before invoking the implementation.\n"
           "   Status: 0 ok, 1 cancelled, 2 invalid input or capacity, 3 caught C++ exception.\n"
           "   On error written is zero. Caller discards output and frees both buffers. */\n"
           "#ifdef __cplusplus\nextern \"C\" {\n#endif\nuint32_t " +
           entrypoint(opt) +
           "(const uint8_t* input, uint32_t length, uint8_t* output, uint32_t capacity,\n"
           "    uint32_t* written, uint32_t cancelled)\n"
           "#ifdef __cplusplus\n    noexcept;\n}\n#else\n    ;\n#endif\n";
}
string bytes(const Json &sample) {
    string result;
    result.reserve(sample.size());
    for (auto &n : sample)
        result.push_back(static_cast<char>(n.get<unsigned>()));
    return result;
}
string request(const string &input, uint32_t capacity, bool cancelled) {
    string data = "CXB1";
    boundary::append(data, cancelled ? 1 : 0);
    boundary::append(data, static_cast<uint32_t>(input.size()));
    boundary::append(data, capacity);
    return data + input;
}
string status_name(uint32_t value) {
    if (value == 0)
        return "ok";
    if (value == 1)
        return "cancelled";
    if (value == 2)
        return "invalid";
    if (value == 3)
        return "exception";
    return "unknown";
}
} // namespace
std::map<string, string> boundary_sources(const Node &n, const Options &o) {
    const auto &spec = interface_spec(n, o);
    auto entry = entrypoint(o);
    // Only a validated module identifier and a qualified name enter C++ text.
    // Sample values are passed through the binary transport at run time.
    string impl =
        "#include <cstdint>\n#include <cstddef>\n#include <span>\n#include <type_traits>\nimport " +
        spec.at("module").get<string>() +
        ";\nextern \"C\" __attribute__((visibility(\"default\"))) std::uint32_t " + entry +
        R"cpp((const std::uint8_t* input, std::uint32_t length, std::uint8_t* output,
    std::uint32_t capacity, std::uint32_t* used,std::uint32_t cancel) noexcept {
    if (!used) return 2;
    *used=0;
    if (cancel>1 || (!input && length) || (!output && capacity)) return 2;
    if (cancel) return 1;
)cpp";
    impl += "    if (length>" + spec.at("maxInputBytes").dump() + "u || capacity>" +
            spec.at("maxOutputBytes").dump() + "u) return 2;\n";
    impl +=
        "    try {\n        auto result=" + spec.at("entry").get<string>() +
        R"cpp((std::span<const std::uint8_t>(input,length), std::span<std::uint8_t>(output,capacity));
        static_assert(std::is_same_v<decltype(result),std::size_t>, "boundary entry must return std::size_t");
        if (result>capacity) return 2;
        *used=static_cast<std::uint32_t>(result);
        return 0;
    } catch (...) {return 3;}
}
)cpp";
    std::map<string, string> sources;
    sources["cx-boundary-plugin"] = impl;
    sources["cx-boundary-worker"] =
        "#include <cx/boundary.hpp>\n" +
        public_header(spec, o).substr(string("#pragma once\n").size()) +
        "\nint main(int argc,char** argv){return cx::boundary::serve(argc,argv,&" + entry + ");}\n";
    if (o.action != "builtin")
        sources["cx-boundary-probe"] =
            "#include <cx/boundary.hpp>\n"
            "int main(int argc,char** argv){return cx::boundary::serve(argc,argv);}\n";
    return sources;
}
int examine_boundary(const Plan &plan, const Compiler &cc, const Options &opt,
                     const std::map<string, Path> &products) {
    auto &node = plan.nodes.at(plan.roots.at(0));
    const auto &spec = interface_spec(node, opt);
    auto api = spec;
    api.erase("cases");
    api.erase("entry");
    api.erase("module");
    api["symbol"] = entrypoint(opt);
    const auto contract = hash(Json::array({api, spec.at("cases")}).dump());
    if (!opt.baseline.empty()) {
        auto file = fs::canonical(path(opt.baseline));
        if (fs::is_directory(file))
            file /= "boundary.json";
        if (!fs::is_regular_file(file) || fs::is_symlink(file) ||
            fs::file_size(file) > 32 * 1024 * 1024)
            fail("boundary", "invalid comparison input");
        auto before = Json::parse(read(file));
        if (before.value("format", "") != "cx-boundary/1" ||
            before.at("contractSha256") != contract || !before.value("passed", false) ||
            before.at("target") != plan.target.id || before.at("mode") != "all")
            fail("boundary",
                 "format, ownership, version, coverage, target or test contract differs");
    }
    Json report = {{"format", "cx-boundary/1"},
                   {"interface", api},
                   {"contractSha256", contract},
                   {"target", plan.target.id},
                   {"host", host().id},
                   {"compiler", cc.data()},
                   {"mode", opt.action},
                   {"sandbox", opt.isolated},
                   {"execution", opt.target_root.empty() ? "native" : "qemu-aarch64"},
                   {"scope", "caller-owned byte buffers; wall clock includes harness, call time "
                             "includes load or IPC; protocol bytes exclude kernel overhead"},
                   {"cases", Json::object()},
                   {"passed", true}};
    Strings modes =
        opt.action == "all" ? Strings{"builtin", "plugin", "process"} : Strings{opt.action};
    for (auto &mode : modes) {
        auto app = products.at(mode == "builtin" ? "worker" : "probe");
        Strings args = {mode};
        if (mode == "plugin")
            args.insert(args.end(), {u8(products.at("plugin")), entrypoint(opt)});
        if (mode == "process") {
            if (!opt.target_root.empty())
                args.insert(args.end(), {u8(opt.target_root / "bin/qemu-aarch64-static"), "-L",
                                         u8(opt.target_root / "usr/aarch64-linux-gnu")});
            args.push_back(u8(products.at("worker")));
        }
        auto [runner, command] = job_command(app, args, node.dir, opt);
        auto check = [&](const string &id, const string &input, uint32_t capacity, bool cancel,
                         const string &expected_status, const string &expected) {
            auto data = request(input, capacity, cancel);
            auto t = std::chrono::steady_clock::now();
            auto r = run_input(runner, command, node.dir, data);
            Json record = {{"exit", r.status},
                           {"wallNs", std::chrono::duration_cast<std::chrono::nanoseconds>(
                                          std::chrono::steady_clock::now() - t)
                                          .count()},
                           {"inputBytes", input.size()},
                           {"transferBytes", mode == "process" ? data.size() + r.out.size() : 0}};
            if (r.status == 0 && r.out.size() >= 12 && r.out.starts_with("CXR1") &&
                boundary::unpack(r.out.data() + 8) == r.out.size() - 12) {
                string output = r.out.substr(12);
                record["status"] = status_name(boundary::unpack(r.out.data() + 4));
                record["outputBytes"] = output.size();
                record["outputSha256"] = hash(output);
                auto pos = r.err.rfind("CX_CALL_NS ");
                if (pos != string::npos) {
                    uint64_t duration = 0;
                    auto rtime = std::from_chars(r.err.data() + pos + 11,
                                                 r.err.data() + r.err.size(), duration);
                    if (rtime.ec == std::errc{})
                        record["callNs"] = duration;
                }
                record["passed"] = record.at("status") == expected_status && output == expected &&
                                   record.contains("callNs");
            } else {
                record["status"] = r.status ? "process-failed" : "invalid-response";
                record["passed"] = false;
                if (!r.err.empty())
                    std::cerr << r.err.substr(0, 1024) << "\n";
            }
            if (record.at("passed") != true)
                report["passed"] = false;
            std::cerr << (record.at("passed") == true ? "    PASS  " : "    FAIL  ") << mode << "/" << id
                 << "  " << record.at("status").get<string>() << "  " << record.at("transferBytes").dump()
                 << " IPC bytes\n";
            report["cases"][mode][id] = std::move(record);
        };
        auto capacity = spec.at("maxOutputBytes").get<uint32_t>();
        for (auto &[id, test] : spec.at("cases").items()) {
            auto input = bytes(test.at("input")), output = bytes(test.at("expected"));
            check(id, input, capacity, false, test.value("status", "ok"), output);
            check(id + "/cancel", input, capacity, true, "cancelled", "");
            if (!output.empty())
                check(id + "/capacity", input, 0, false, "invalid", "");
        }
    }
    if (report.at("passed") == true && !opt.out.empty()) {
        auto destination = fs::absolute(path(opt.out)).lexically_normal();
        if (fs::exists(destination) || fs::is_symlink(destination))
            fail("boundary", "choose a new bundle directory");
        fs::create_directories(destination.parent_path());
        auto temp = destination.parent_path() / (".cx-boundary-" + nonce());
        if (!fs::create_directory(temp))
            fail("boundary", "unable to create staging directory");
        try {
            fs::create_directories(temp / "lib");
            fs::create_directories(temp / "bin");
            write(temp / ("include/cx_" + opt.label + ".h"), public_header(spec, opt));
#ifdef _WIN32
            fs::copy_file(products.at("plugin"), temp / ("lib/cx_" + opt.label + ".dll"));
#else
            fs::copy_file(products.at("plugin"), temp / ("lib/libcx_" + opt.label + ".so"));
#endif
            fs::copy_file(products.at("worker"),
                          binary(temp / ("bin/cx_" + opt.label + "-worker")));
            write(temp / "protocol.md",
                  "# CX byte interface v1\n\nEach worker accepts a single frame on stdin and "
                  "writes one frame to stdout. "
                  "Close the input stream after the request. Each integer occupies four bytes in "
                  "little-endian order.\n\n"
                  "A request starts with CXB1, followed by the cancellation flag (0 or 1), the "
                  "input length, the output capacity, then the input bytes. "
                  "A response starts with CXR1, followed by the status, the output length, then "
                  "the output bytes. "
                  "A nonzero status carries no data. The maximum frame payload is 4 MiB. "
                  "Applications must also enforce the interface limits in boundary.json.\n\n"
                  "Treat the plugin as trusted code. Run the worker under appropriate OS controls "
                  "for process isolation. "
                  "The caller provides all C buffers and releases them after return. Serialize "
                  "calls to a given plugin instance.\n");
            for (auto &file : fs::recursive_directory_iterator(temp))
                if (file.is_regular_file())
                    report["files"][u8(file.path().lexically_relative(temp))] =
                        file_hash(file.path());
            write(temp / "boundary.json", report.dump(2) + "\n");
            fs::rename(temp, destination);
        } catch (...) {
            std::error_code ec;
            fs::remove_all(temp, ec);
            throw;
        }
    }
    save_snapshot(plan.root, "boundary/" + node.alias + "/" + opt.label, report);
    if (opt.json)
        std::cout << report.dump(2) << "\n";
    return report.at("passed") == true ? 0 : 1;
}
} // namespace cx
