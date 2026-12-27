#include "cx.hpp"
#include <iostream>
#include <algorithm>
#include <chrono>
#include <regex>
#include <sstream>

namespace cx {
namespace {
using Duration = long long;
struct Timing {
    Duration micros = 0, count = 0, max = 0;
    string detail;
    void sample(Duration elapsed, const string &subject = {}) {
        micros += elapsed;
        ++count;
        if (elapsed > max) {
            max = elapsed;
            detail = subject;
        }
    }
    Json data() const {
        return {{"totalUs", micros}, {"count", count}, {"maxUs", max}, {"slowest", detail}};
    }
};
bool match(const Options &o, const string &name, const string &detail) {
    return o.filter.empty() || name.contains(o.filter) || detail.contains(o.filter);
}
struct Events {
    std::map<string, Timing> totals;
    Json interesting = Json::array();
    void add(const Options &o, string name, string detail, Duration start, Duration elapsed) {
        if (!match(o, name, detail))
            return;
        totals[name].sample(elapsed, detail);
        Json event = {{"event", name}, {"durationUs", elapsed}, {"detail", detail}};
        if (start >= 0)
            event["startUs"] = start;
        interesting.push_back(std::move(event));
    }
    void clang(const Options &o, const string &raw) {
        auto data = Json::parse(raw);
        for (const auto &item : data.at("traceEvents")) {
            if (item.value("ph", "") != "X" || !item.contains("dur"))
                continue;
            auto name = item.value("name", "");
            if (name.starts_with("Total "))
                continue;
            auto args = item.value("args", Json::object());
            string detail = args.value("detail", "");
            if (auto loc = args.find("file"); loc != args.end() && loc->is_string()) {
                if (!detail.empty())
                    detail += " / ";
                detail += loc->get<string>();
                if (args.contains("line"))
                    detail += ":" + args.at("line").dump();
            }
            add(o, name, detail, item.value("ts", 0LL), item.at("dur").get<Duration>());
        }
    }
    void gcc(const Options &o, const string &raw) {
        // GCC reports phase times and nested passes. Their inclusive costs
        // are deliberately kept separate, otherwise we'd double-count them.
        static const std::regex time(R"(^\s*([^:]+?)\s*:\s*([0-9]+[.,][0-9]+)\s+.*$)");
        std::istringstream lines(raw);
        string line;
        while (std::getline(lines, line)) {
            std::smatch m;
            if (line.ends_with('\r'))
                line.pop_back();
            if (!std::regex_match(line, m, time))
                continue;
            auto name = trim(m[1].str()), value = m[2].str();
            std::replace(value.begin(), value.end(), ',', '.');
            auto duration = static_cast<Duration>(std::stod(value) * 1e6 + 0.5);
            add(o, name, "", -1, duration);
        }
    }
    Json result(int limit) {
        Json by_name = Json::object();
        for (auto &[name, timing] : totals)
            by_name[name] = timing.data();
        std::stable_sort(interesting.begin(), interesting.end(), [](const Json &a, const Json &b) {
            return a.at("durationUs") > b.at("durationUs");
        });
        auto count = interesting.size();
        if (count > static_cast<size_t>(limit))
            interesting.erase(interesting.begin() + limit, interesting.end());
        return {{"groups", by_name}, {"eventCount", count}, {"events", std::move(interesting)}};
    }
};
Json compare_trace(const Json &older, const Json &newer) {
    if (!older.is_object() || older.value("schema", 0) != 1)
        fail("trace", "baseline unavailable, first use --save NAME");
    for (auto key : {"target", "label", "compiler", "filter", "kind"})
        if (older.at(key) != newer.at(key))
            fail("trace", string("different ") + key + " in selected baseline");
    const auto &a = older.at("groups");
    const auto &b = newer.at("groups");
    std::set<string> names;
    for (auto &[name, _] : a.items())
        names.insert(name);
    for (auto &[name, _] : b.items())
        names.insert(name);
    Json groups = Json::array();
    for (const auto &name : names) {
        auto then = a.value(name, Json::object()), now = b.value(name, Json::object());
        auto delta = now.value("totalUs", 0LL) - then.value("totalUs", 0LL);
        auto count = now.value("count", 0LL) - then.value("count", 0LL);
        if (delta || count)
            groups.push_back({{"event", name}, {"deltaUs", delta}, {"deltaCount", count}});
    }
    std::stable_sort(groups.begin(), groups.end(), [](const Json &a, const Json &b) {
        return std::abs(a.at("deltaUs").get<Duration>()) >
               std::abs(b.at("deltaUs").get<Duration>());
    });
    return {
        {"baselineKey", older.at("key")},
        {"deltaWallUs", newer.value("wallUs", 0LL) - older.value("wallUs", 0LL)},
        {"deltaPeakRssBytes", newer.value("peakRssBytes", 0LL) - older.value("peakRssBytes", 0LL)},
        {"groups", groups},
        {"sameArguments", older.at("recipe") == newer.at("recipe")}};
}
struct Scratch {
    Path dir;
    explicit Scratch(const Path &base) : dir(base / ("trace-" + nonce())) {
        if (!fs::create_directory(dir))
            fail("trace", "cannot create compiler trace directory");
        fs::permissions(dir, fs::perms::owner_all);
    }
    ~Scratch() {
        std::error_code ignored;
        fs::remove_all(dir, ignored);
    }
};
} // namespace
int trace_compile(const Plan &plan, const Compiler &cc, const Options &o, const Json &summary) {
    std::vector<const Json *> selected;
    std::set<string> unique;
    for (const auto &u : summary.at("units")) {
        if (u.value("executionRole", "target") == "host")
            continue;
        if (u.at("label") != o.source && u.at("source") != o.source && u.at("module") != o.source &&
            !u.at("source").get<string>().ends_with("/" + o.source))
            continue;
        if (unique.insert(u.at("key").get<string>()).second)
            selected.push_back(&u);
    }
    if (selected.empty())
        fail("trace", "select a source or module from cx graph");
    if (selected.size() != 1)
        fail("trace", "ambiguous source. Supply an exact path and select a single package.");
    auto &unit = *selected.front();
    Path cwd = path(unit.at("directory")), source = path(unit.at("source"));
    auto id = file_hash(source);
    if (id != unit.at("sourceSha256").get<string>())
        fail("stale", "the selected source has changed");
    auto args = unit.at("arguments").get<Strings>();
    if (args.size() < 5 || args[args.size() - 2] != "-o" || args[args.size() - 4] != "-c" ||
        args.front() != u8(cc.exe))
        fail("trace", "invalid compile recipe");
    auto recipe = hash(Json(args).dump());
    // An explicit CX header-unit mapper is read-only in a consumer.
    // Its paths and the native project include paths are relative to cwd.
    bool mapped = std::any_of(args.begin(), args.end(),
                              [](const auto &s) { return s.starts_with("-fmodule-mapper="); });
    bool gcc_modules =
        !mapped && !cc.clang && std::find(args.begin(), args.end(), "-fmodules") != args.end();
    Scratch tmp(gcc_modules ? cwd.parent_path() : plan.root / ".cx");
    if (gcc_modules) {
        auto gcm = cwd / "gcm.cache";
        if (fs::is_directory(gcm)) {
            for (const auto &item : fs::recursive_directory_iterator(gcm))
                if (fs::is_symlink(item.path()))
                    fail("trace", "unexpected symbolic link in GCC module directory");
            fs::copy(gcm, tmp.dir / "gcm.cache", fs::copy_options::recursive);
        }
        // Keep relative source paths and GCC's mapper side effects isolated.
        cwd = tmp.dir;
    }
    auto raw = tmp.dir / "timeline.json", resources = tmp.dir / "usage.txt";
    args.back() = u8(tmp.dir / "trace.o");
    for (auto &a : args)
        if (a.starts_with("-fmodule-output="))
            a = "-fmodule-output=" + u8(tmp.dir / "probe.pcm");
    if (cc.clang)
        args.insert(args.end(), {"-ftime-trace=" + u8(raw), "-ftime-trace-granularity=0"});
    else
        args.push_back("-ftime-report");
#ifdef _WIN32
    args.insert(args.begin(), {"__winjob", "0", "trace", u8(tmp.dir)});
    auto profiler = this_exe();
#else
    args.insert(args.begin(), {"-f", "%M %F %R", "-o", u8(resources), "--"});
    auto profiler = tool("time");
#endif
    auto start = std::chrono::steady_clock::now();
    auto result = run_process(profiler, args, cwd);
    auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
                       std::chrono::steady_clock::now() - start)
                       .count();
    if (result.status)
        fail("trace", "compiler profiling failed\n" + result.err + result.out);
    if (file_hash(source) != id)
        fail("stale", "source changed while recording trace");
    std::istringstream metrics(read(resources));
    Duration rss, major, minor;
    if (!(metrics >> rss >> major >> minor))
        fail("trace", "missing process resource measurements");
    auto raw_text = cc.clang ? read(raw) : result.err;
    Events events;
    if (cc.clang)
        events.clang(o, raw_text);
    else
        events.gcc(o, raw_text);
    auto report = events.result(o.limit);
    report.update(Json{
        {"schema", 1},
        {"target", plan.target.id},
        {"compiler", cc.data()},
        {"label", unit.at("label")},
        {"key", unit.at("key")},
        {"recipe", recipe},
        {"sourceSha256", id},
        {"filter", o.filter},
        {"wallUs", elapsed},
        {"peakRssBytes", rss * 1024},
#ifdef _WIN32
        {"peakRssMethod", "maximum observed process working set in compiler job, 3 ms polling"},
        {"pageFaults", major},
        {"peakJobCommittedBytes", minor},
        {"majorPageFaults", nullptr},
        {"minorPageFaults", nullptr},
#else
        {"majorPageFaults", major},
        {"minorPageFaults", minor},
#endif
        {"kind", cc.clang ? "clang-time-trace" : "gcc-time-report"},
        {"scope", "isolated recompilation, existing imports, inclusive compiler events"},
        {"valuesObserved", false}});
    if (!o.baseline.empty())
        report["comparison"] =
            compare_trace(load_snapshot(plan.root, "trace/" + o.baseline), report);
    if (!o.out.empty()) {
        auto file = fs::absolute(path(o.out));
        if (fs::exists(file) || fs::is_symlink(file))
            fail("trace", "choose a new trace file");
        write(file, raw_text);
        report["rawFile"] = u8(file);
        report["rawSha256"] = hash(raw_text);
    }
    if (!o.save.empty())
        save_snapshot(plan.root, "trace/" + o.save, report);
    save_snapshot(plan.root, "trace/latest", report);
    if (o.json) {
        std::cout << report.dump(2) << "\n";
        return 0;
    }
    std::cout << unit.at("label").get<string>() << "  " << elapsed / 1000.0 << " ms, " << rss / 1024.0
         << " MiB peak RSS\n";
    for (auto &event : report.at("events"))
        std::cout << "  " << event.at("durationUs").get<Duration>() / 1000.0 << " ms  "
             << event.at("event").get<string>() << "  " << event.at("detail").get<string>() << "\n";
    if (report.contains("comparison")) {
        const auto &c = report.at("comparison");
        std::cout << "Delta  " << c.at("deltaWallUs").get<Duration>() / 1000.0 << " ms  "
             << c.at("deltaPeakRssBytes").dump() << " bytes\n";
        if (!c.at("sameArguments").get<bool>())
            std::cout << "Compiler arguments changed\n";
    }
    return 0;
}
} // namespace cx
