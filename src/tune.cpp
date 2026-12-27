#include "runner.hpp"
#include <iostream>
#include "sdk.hpp"
#include "../support/cx/device.hpp"
#include "../support/cx/criteria.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <iomanip>
#include <regex>
#include <sstream>

namespace cx {
namespace {
Json contract(const Plan &plan, const Node &node, const Compiler &cc) {
    Json entries = Json::object();
    std::set<string> scanned;
    std::function<void(const Node &)> visit = [&](const Node &part) {
        if (!scanned.insert(part.id).second)
            return;
        auto &entry = entries[part.id];
        entry["manifest"] = hash(part.cfg.dump());
        for (auto folder : {"src", "include", "benches"}) {
            Path root = part.dir / folder;
            if (!fs::exists(root))
                continue;
            if (fs::is_symlink(root))
                fail("tune", "redirected source directory " + u8(root));
            for (auto &it : fs::recursive_directory_iterator(root)) {
                if (fs::is_symlink(it.path()))
                    fail("tune", "symlink in measured sources " + u8(it.path()));
                if (it.is_regular_file())
                    entry["files"][u8(it.path().lexically_relative(part.dir))] =
                        file_hash(it.path());
            }
        }
        for (auto &[_, tool] : part.cfg.at("generate").items())
            for (auto &name : tool.at("inputs").get<Strings>())
                entry["inputs"][name] = file_hash(local(part.dir, name, "generator input"));
        for (auto &id : part.deps)
            visit(plan.nodes.at(id));
        for (auto &id : part.tools)
            visit(plan.nodes.at(id));
    };
    visit(node);
    return {{"sourceSha256", hash(entries.dump())},
            {"target", plan.target.id},
            {"sdk", active_sdk()},
            {"compiler", cc.family},
            {"version", cc.version},
            {"triple", cc.triple},
            {"targetSdk", cc.target_id}};
}

Path policy_file(const Node &n) {
    auto f = n.dir / "cx.dispatch.lock";
    if (fs::is_symlink(f) || !inside(n.dir, f))
        fail("tune", "unsafe dispatch lock path");
    return f;
}
Json policies(const Node &n) {
    auto file = policy_file(n);
    if (!fs::exists(file))
        return {{"format", "cx-dispatch/1"}, {"policies", Json::object()}};
    if (!fs::is_regular_file(file) || fs::file_size(file) > 16 * 1024 * 1024)
        fail("tune", "invalid dispatch lock");
    auto doc = Json::parse(read(file));
    if (doc.value("format", "") != "cx-dispatch/1" || !doc.at("policies").is_object())
        fail("tune", "incompatible dispatch lock");
    return doc;
}

bool fits(const Json &policy, const Json &stamp, const Json &spec) {
    if (policy.value("eligible", false) != true || policy.at("environment") != stamp ||
        policy.at("criteriaSha256") != hash(spec.dump()) ||
        policy.at("fallback") != spec.at("fallback"))
        return false;
    const auto &names = spec.at("backends");
    if (policy.at("buckets").size() != spec.at("cases").size())
        return false;
    for (auto &[id, _] : spec.at("cases").items()) {
        auto &bucket = policy.at("buckets").at(id);
        auto &choice = bucket.at("choice");
        if (std::find(names.begin(), names.end(), choice) == names.end())
            return false;
        for (auto key : {choice, spec.at("fallback")})
            if (bucket.at("results").at(key.get<string>()).at("status") != "qualified")
                return false;
    }
    return true;
}

Json checked_policy(const Json &entry, const Json &stamp, const Json &spec, const string &driver) {
    auto &evidence = entry.at("evidence");
    if (hash(evidence.dump()) != entry.at("sha256").get<string>() ||
        evidence.at("driver") != driver || !fits(evidence, stamp, spec))
        fail("tune", "the approved dispatch policy is stale or invalid. Run cx tune " + driver +
                         " and review it again");
    return evidence;
}

// CPU strings are untrusted input. Encode every byte as a fixed-width octal escape.
string literal(const string &value) {
    std::ostringstream os;
    os << '"' << std::oct << std::setfill('0');
    for (unsigned char c : value)
        os << "\\" << std::setw(3) << static_cast<unsigned int>(c);
    os << '"';
    return os.str();
}

struct Measurement {
    std::vector<double> samples;
    uint64_t peak = 0;
    string error;
    bool eligible() const { return error.empty(); }
    void take(const Node &n, const Options &o, const Path &exe, const string &backend,
              const string &id, const Json &entry, bool cancel, bool save) {
        if (!eligible())
            return;
        auto values = entry.at("input").dump();
        auto args = Strings{"--cx-tune", backend, id, values, cancel ? "cancel" : "measure"};
        auto start = std::chrono::steady_clock::now();
        auto result = run_job(exe, args, n.dir, o, true);
        auto ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                .count();
        if (result.status) {
            error = "exit " + std::to_string(result.status);
            return;
        }
        Json event;
        std::istringstream out(result.out);
        for (string line; std::getline(out, line);)
            if (line.starts_with("CX_RESULT ")) {
                if (!event.is_null()) {
                    error = "multiple observations";
                    return;
                }
                event = Json::parse(line.substr(10), nullptr, false);
                if (!event.is_object()) {
                    error = "invalid observation";
                    return;
                }
            }
        if (!event.is_object() || !event.contains("peakExtraBytes") ||
            !event.at("peakExtraBytes").is_number_unsigned() || !event.contains("cancelled") ||
            !event.at("cancelled").is_boolean()) {
            error = "insufficient evidence";
            return;
        }
        peak = std::max(peak, event.at("peakExtraBytes").get<uint64_t>());
        if (peak > entry.at("peakExtraBytes").get<uint64_t>()) {
            error = "peak memory budget exceeded";
            return;
        }
        if (event.at("cancelled") != cancel) {
            error = "cancellation contract failed";
            return;
        }
        if (cancel)
            return;
        if (!event.contains("value") || !cx::value_matches(event.at("value"), entry.at("expected"),
                                                           entry.value("tolerance", 0.))) {
            error = "output mismatch";
            return;
        }
        if (save)
            samples.push_back(ms);
    }
    Json summary(size_t count) {
        if (!eligible() || samples.size() != count)
            return {{"status", "excluded"},
                    {"reason", error.empty() ? "incomplete measurement" : error},
                    {"samples", samples.size()},
                    {"peakExtraBytes", peak}};
        std::sort(samples.begin(), samples.end());
        return {{"status", "qualified"},
                {"samples", count},
                {"peakExtraBytes", peak},
                {"medianMs", (samples[(count - 1) / 2] + samples[count / 2]) / 2},
                {"p95Ms", samples[(95 * count + 99) / 100 - 1]},
                {"minMs", samples.front()},
                {"maxMs", samples.back()}};
    }
};
} // namespace
void dispatch_header(const Plan &plan, const Node &node, const Compiler &cc, const Options &opt,
                     const Path &dir) {
    auto include = dir / "cx";
    fs::create_directories(include);
    auto device = this_exe().parent_path().parent_path() / "support/cx/device.hpp";
    string code = read(device) + R"cpp(
#include <optional>
#include <string_view>
namespace cx {
[[maybe_unused]] static inline std::optional<std::string_view> dispatch(
        [[maybe_unused]] std::string_view driver, [[maybe_unused]] std::string_view bucket) {
)cpp";
    if (opt.command != "tune") {
        auto entries = policies(node).at("policies");
        auto selected = entries.value(plan.target.id, Json::object());
        auto stamp = contract(plan, node, cc);
        for (auto &[name, spec] : node.cfg.at("tuning").items()) {
            if (!selected.contains(name))
                continue;
            auto evidence = checked_policy(selected.at(name), stamp, spec, name);
            auto cpu = evidence.at("cpu").get<string>();
            if (cpu.empty() || cpu.size() > 16384)
                fail("tune", "invalid CPU evidence");
            code += "  if(driver==" + literal(name) + ") {\n";
            code += "    static const bool matched = detail::cpu_class()==" + literal(cpu) + ";\n";
            code += "    (void) matched;\n";
            auto fallback = spec.at("fallback").get<string>();
            for (auto &[id, bucket] : evidence.at("buckets").items()) {
                auto choice = bucket.at("choice").get<string>();
                code += "    if(bucket==" + literal(id) + ") return ";
                if (opt.release && !opt.asan && !opt.ubsan && !opt.tsan && choice != fallback)
                    code += "matched?" + literal(choice) + ":";
                code += literal(fallback) + ";\n";
            }
            code += "  }\n";
        }
    }
    code += "  return std::nullopt;\n}\n} // namespace cx\n";
    auto file = include / "dispatch.hpp";
    if (!fs::is_regular_file(file) || read(file) != code)
        write(file, code);
}

Json measure_backends(const Plan &plan, const Node &node, const Compiler &cc, const Options &opt,
                      const Path &exe) {
    const auto &driver = opt.label;
    if (!node.cfg.contains("tuning") || !node.cfg.at("tuning").contains(driver))
        fail("tune", "add [tuning." + driver + "] to cx.toml");
    if (plan.target.id != host().id || !opt.target_root.empty())
        fail("tune", "time backends on the native target device. Emulator latency is not a release "
                     "measurement");
    auto stamp = contract(plan, node, cc);
    auto program = file_hash(exe);
    auto key = "tune/" + node.alias + "/" + driver + "/";
    const auto &spec = node.cfg.at("tuning").at(driver);
    auto file = policies(node);
    auto &entries = file["policies"][plan.target.id];
    if (opt.dry) {
        if (!entries.contains(driver))
            fail("tune", "no approved dispatch on this target");
        auto evidence = checked_policy(entries.at(driver), stamp, spec, driver);
        if (evidence.at("driverSha256") != program)
            fail("tune", "the measurement driver changed");
        if (!opt.json)
            std::cout << entries.at(driver).dump(2) << "\n";
        return entries.at(driver).at("evidence");
    }
    auto cpu = detail::cpu_class();
    if (cpu.empty() || cpu.size() > 16384)
        fail("tune", "the native CPU class is unavailable");
    if (!opt.source.empty()) {
        if (!std::regex_match(opt.source, std::regex("[0-9a-f]{64}")))
            fail("tune", "--approve needs a complete measurement digest");
        auto decision = load_snapshot(plan.root, key + opt.source);
        if (!decision.is_object() || hash(decision.dump()) != opt.source)
            fail("tune", "missing or corrupt measurement");
        if (decision.at("driver") != driver || !fits(decision, stamp, spec) ||
            decision.at("driverSha256") != program || decision.at("cpu") != cpu)
            fail("tune", "measurement is incomplete or stale. Collect fresh evidence");
        entries[driver] = {{"sha256", opt.source}, {"evidence", decision}};
        write(policy_file(node), file.dump(2) + "\n");
        std::cerr << "Approved  " << driver << "  " << opt.source << "\n";
        decision["approved"] = opt.source;
        return decision;
    }
    auto backends = spec.at("backends").get<Strings>();
    auto fallback = spec.at("fallback").get<string>();
    auto count = opt.repeat ? opt.repeat : 21;
    auto gain = spec.value("minimumGainPercent", 5);
    auto settings = opt;
    if (!settings.timeout)
        settings.timeout = 30;
    Json result = {
        {"format", "cx-tune/1"},
        {"driver", driver},
        {"environment", stamp},
        {"driverSha256", program},
        {"criteriaSha256", hash(spec.dump())},
        {"cpu", cpu},
        {"fallback", fallback},
        {"eligible", true},
        {"repeat", count},
        {"warmup", opt.warmup},
        {"sandbox", opt.isolated},
        {"timeout", settings.timeout},
        {"minimumGainPercent", gain},
        {"scope", "wall time from process launch through exit, including transfer and setup"},
        {"memory", "driver-reported peak extra bytes"},
        {"buckets", Json::object()}};
    for (auto &[id, sample] : spec.at("cases").items()) {
        std::map<string, Measurement> measured;
        if (sample.at("cancellation") == true)
            for (auto &backend : backends)
                measured[backend].take(node, settings, exe, backend, id, sample, true, false);
        // Rotate the run order so fixed positions do not always benefit the same backend.
        for (int step = -opt.warmup; step < count; ++step)
            for (size_t k = 0; k < backends.size(); ++k) {
                auto &backend = backends[(k + step + opt.warmup) % backends.size()];
                measured[backend].take(node, settings, exe, backend, id, sample, false, step >= 0);
            }
        auto &bucket = result["buckets"][id];
        auto &rows = bucket["results"];
        for (auto &[backend, m] : measured) {
            rows[backend] = m.summary(count);
            if (!opt.json) {
                std::cout << driver << "/" << id << "  " << backend << "  ";
                if (m.eligible())
                    std::cout << "p95 " << rows[backend].at("p95Ms").dump() << " ms, peak " << m.peak << " B\n";
                else
                    std::cout << "excluded (" << m.error << ")\n";
            }
        }
        if (rows.at(fallback).at("status") != "qualified") {
            bucket["choice"] = nullptr;
            result["eligible"] = false;
            std::cerr << "cx[tune] no qualified generic path for " << id << "\n";
            continue;
        }
        auto baseline = rows.at(fallback).at("p95Ms").get<double>();
        double best = baseline;
        auto choice = fallback;
        for (auto &backend : backends) {
            if (rows.at(backend).at("status") != "qualified")
                continue;
            auto p95 = rows.at(backend).at("p95Ms").get<double>();
            if (p95 < best && p95 <= baseline * (1. - gain / 100.)) {
                best = p95;
                choice = backend;
            }
        }
        bucket["choice"] = choice;
        if (!opt.json)
            std::cout << "  Selected  " << choice << "  (" << id << ")\n";
    }
    if (contract(plan, node, cc) != stamp || program != file_hash(exe) ||
        cpu != detail::cpu_class())
        fail("stale", "inputs or device changed during measurement");
    auto id = hash(result.dump());
    if (result.at("eligible") == true) {
        save_snapshot(plan.root, key + id, result);
        std::cerr << "  Review  cx tune " << driver << " -p " << node.alias << " --approve " << id
             << "\n";
    }
    result["digest"] = id;
    return result;
}
} // namespace cx
