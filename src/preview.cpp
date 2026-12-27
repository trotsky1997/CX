#include "scenario.hpp"
#include <iostream>
#include "snapshot.hpp"
#include "codec.hpp"
#include "digest.hpp"
#include <algorithm>
#include <chrono>
#include <sstream>
#include <regex>

namespace cx {
namespace {
constexpr size_t max_sample = 8 * 1024 * 1024;
constexpr size_t max_packet = 16 * 1024 * 1024;

Path sample_path(const Path &pkg, const string &name) {
    auto f = local(pkg, name, "sample file");
    if (name.empty() || f != pkg / path(name) || u8(f.lexically_relative(pkg)) != name ||
        !(name.starts_with("assets/") || name.starts_with("samples/")))
        fail("scenario", "inputs must be regular data files under assets/ or samples/: " + name);
    for (auto &part : path(name))
        if (u8(part).starts_with("."))
            fail("scenario", "hidden sample path");
    static const std::set<string> permitted = {".bin",  ".rgba", ".txt",  ".json", ".csv", ".png",
                                               ".jpg",  ".jpeg", ".webp", ".ppm",  ".dat", ".raw",
                                               ".yaml", ".yml",  ".xml",  ".bmp",  ".pbm", ".gif",
                                               ".rgb",  ".data", ".wav",  ".tiff"};
    if (!permitted.contains(u8(f.extension())))
        fail("scenario", "unsupported sample extension: " + name);
    return f;
}
string decode(const string &data) {
    if (auto bytes = unbase64(data, max_sample))
        return std::move(*bytes);
    fail("scenario", "invalid or oversized sample encoding");
}
Json shareable(const Json &obs) {
    Json fields = Json::object();
    for (auto key :
         {"schema", "program", "contractId", "compiler", "host", "profile", "status", "binary",
          "sandbox", "bindingStatus", "calls", "exitCode", "actual", "constant",
          "constantMatchesRuntime", "elapsedMs", "unixMs", "sources", "dependencies"})
        if (obs.contains(key))
            fields[key] = obs.at(key);
    return fields;
}
void verify_packet(const Json &doc, const Json &record) {
    if (!doc.is_object() || doc.value("format", "") != "cx-scenario-evidence/1" ||
        doc.at("scenario") != record || doc.at("contractId") != hash(record.dump()) ||
        doc.at("observation").at("contractId") != doc.at("contractId") ||
        !doc.at("attachments").is_object())
        fail("integrity", "scenario exchange contract mismatch");
    auto copy = doc;
    copy.erase("id");
    if (doc.at("id") != hash(copy.dump()))
        fail("integrity", "scenario exchange content mismatch");
    auto &obs = doc.at("observation");
    if (!obs.contains("actual") || obs.value("exitCode", -1) != 0 || obs != shareable(obs))
        fail("scenario", "a reference needs a completed observation");
    auto inputs = record.value("inputs", Json::object());
    size_t total = 0;
    for (auto &[key, v] : doc.at("attachments").items()) {
        if (!inputs.contains(key) || !v.is_string())
            fail("scenario", "attachment is not pinned: " + key);
        auto bytes = decode(v.get_ref<const string &>());
        total += bytes.size();
        if (total > max_sample || hash(bytes) != inputs.at(key).get<string>())
            fail("integrity", "sample limit or digest mismatch: " + key);
    }
}
Json read_packet(const Path &file) {
    if (!fs::is_regular_file(file) || fs::is_symlink(file) || fs::file_size(file) > max_packet)
        fail("scenario", "expected a regular file up to 16 MiB");
    return Json::parse(read(file));
}
} // namespace

Json scenario_reference(const Path &folder, const Json &spec) {
    auto file = folder / "reference.json";
    if (!fs::exists(file) && !fs::is_symlink(file))
        return nullptr;
    auto packet = read_packet(file);
    verify_packet(packet, spec);
    return packet;
}

Json scenario_inputs(const Path &pkg, const Json &expected, const Strings &files) {
    if (!expected.is_object() || expected.size() + files.size() > 64)
        fail("scenario", "expected at most 64 data inputs");
    Json result = Json::object();
    auto add = [&](const string &name) {
        auto file = sample_path(pkg, name);
        if (result.contains(name))
            fail("scenario", "duplicate input: " + name);
        if (!fs::is_regular_file(file) || fs::is_symlink(file))
            fail("missing-input", "scenario not executed, missing " + name);
        auto id = file_hash(file);
        if (expected.contains(name) && expected.at(name) != id)
            fail("input-changed", "scenario input digest differs: " + name +
                                      ". Restore the original sample or derive another scenario.");
        result[name] = id;
    };
    for (auto &[name, _] : expected.items())
        add(name);
    for (auto &name : files)
        add(name);
    return result;
}
int export_call(const Options &o, const Path &folder, const Json &record, const Path &pkg) {
    auto dest = fs::absolute(path(o.out));
    if (o.out.empty() || fs::exists(dest) || fs::is_symlink(dest))
        fail("scenario", "specify a new --out file");
    Json doc = record;
    if (o.evidence) {
        auto log = scenario_history(folder, record);
        size_t n = o.repeat ? size_t(o.repeat) : log.size();
        if (!n || n > log.size())
            fail("scenario", "choose an existing observation with --at");
        auto &observation = log.at(n - 1);
        auto inputs = record.value("inputs", Json::object());
        Json blobs = Json::object();
        size_t total = 0;
        for (auto &key : o.attach_files) {
            if (!inputs.contains(key) || blobs.contains(key))
                fail("scenario", "expected a distinct pinned sample: " + key);
            auto file = sample_path(pkg, key);
            if (!fs::is_regular_file(file) || fs::file_size(file) > max_sample - total)
                fail("scenario", "attachments require up to 8 MiB of regular files");
            auto bytes = read(file);
            total += bytes.size();
            if (total > max_sample || hash(bytes) != inputs.at(key).get<string>())
                fail("integrity", "attachment differs from pinned sample: " + key);
            blobs[key] = base64(bytes);
        }
        doc = {{"format", "cx-scenario-evidence/1"},
               {"scenario", record},
               {"contractId", hash(record.dump())},
               {"observation", shareable(observation)},
               {"attachments", std::move(blobs)}};
        doc["id"] = hash(doc.dump());
        verify_packet(doc, record);
    }
    auto data = doc.dump(2) + "\n";
    if (data.size() > (o.evidence ? max_packet : 1024 * 1024))
        fail("scenario", "exchange file exceeds limit");
    write(dest, data);
    if (o.json)
        std::cout << Json{{"schema", 1},
                     {"path", u8(dest)},
                     {"sha256", hash(data)},
                     {"evidence", o.evidence},
                     {"attachments", o.attach_files}}
                    .dump(2)
             << "\n";
    else {
        std::cout << u8(dest) << "\n";
        std::cerr << " SHA-256  " << hash(data) << "\n";
    }
    return 0;
}
int import_call(const Options &o, const Path &root) {
    auto src = path(o.label);
    if (!fs::is_regular_file(src) || fs::file_size(src) > max_packet || fs::is_symlink(src))
        fail("scenario", "invalid import");
    auto bytes = read(src);
    if (!o.trusted_digest.empty() && o.trusted_digest != hash(bytes))
        fail("integrity", "scenario exchange does not match --sha256");
    auto doc = Json::parse(bytes);
    const bool packet = doc.is_object() && doc.contains("format");
    const auto &record = packet ? doc.at("scenario") : doc;
    check_scenario(record);
    if (packet)
        verify_packet(doc, record);
    if (record.dump().size() > 1024 * 1024)
        fail("scenario", "oversized scenario");
    auto dir = scenario_directory(root, record.at("name"));
    auto declared = record.value("inputs", Json::object());
    for (auto &[key, id] : declared.items()) {
        sample_path(root, key);
        if (!id.is_string() || !std::regex_match(id.get<string>(), std::regex("[0-9a-f]{64}")))
            fail("scenario", "bad input digest");
    }
    if (fs::exists(dir) || fs::is_symlink(dir))
        fail("scenario", "name already exists");
    fs::create_directories(dir.parent_path());
    Lock guard(root / ".cx/build.lock");
    auto tmp = dir.parent_path() / (".import-" + nonce());
    if (!fs::create_directory(tmp))
        fail("scenario", "cannot stage scenario exchange");
    try {
        write(tmp / "scenario.json", record.dump(2) + "\n");
        if (packet)
            write(tmp / "reference.json", doc.dump(2) + "\n");
        fs::rename(tmp, dir);
    } catch (...) {
        std::error_code ec;
        fs::remove_all(tmp, ec);
        throw;
    }
    if (o.json)
        std::cout << Json{{"schema", 1},
                     {"name", record.at("name")},
                     {"hasReference", packet},
                     {"sha256", hash(bytes)},
                     {"executed", false}}
                    .dump(2)
             << "\n";
    else
        std::cerr << "Imported  " << record.at("name").dump()
             << ". Review the expression, data, and project before executing it.\n";
    return 0;
}

Json load_overlay(const string &source) {
    if (source.empty())
        return Json::object();
    constexpr size_t limit = 32 * 1024 * 1024;
    if (source == "-") {
        string bytes;
        char buf[8192];
        while (std::cin.read(buf, sizeof(buf)) || std::cin.gcount()) {
            bytes.append(buf, std::cin.gcount());
            if (bytes.size() > limit)
                fail("change", "overlay exceeds 32 MiB");
        }
        return Json::parse(bytes);
    }
    auto file = path(source);
    if (!fs::is_regular_file(file) || fs::file_size(file) > limit)
        fail("change", "expected an overlay JSON file up to 32 MiB");
    return Json::parse(read(file));
}
namespace {
string html(const string &s) {
    string result;
    for (auto c : s) {
        switch (c) {
        case '<':
            result += "&lt;";
            break;
        case '>':
            result += "&gt;";
            break;
        case '&':
            result += "&amp;";
            break;
        case '"':
            result += "&quot;";
            break;
        default:
            result += c;
        }
    }
    return result;
}
string rgba(const Json &value) {
    if (!value.is_array() || value.size() != 4)
        return {};
    for (auto &v : value)
        if (!v.is_number_integer() || v < 0 || v > 255)
            return {};
    return "<div class=\"tile\"><span style=\"background:rgba(" + value[0].dump() + "," +
           value[1].dump() + "," + value[2].dump() + "," +
           std::to_string(value[3].get<double>() / 255.) + ")\"></span></div>";
}
void render(const Json &report, const Path &dest) {
    std::ostringstream page;
    page << R"html(<!doctype html><html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'none';style-src 'unsafe-inline'">
<title>CX | Scenario comparison</title>
<style>
*{box-sizing:border-box}body{background:#f5f5ef;color:#162d2a;font:16px/1.5 system-ui;margin:0 auto;padding:5% 6%;max-width:1200px}
header{display:flex;justify-content:space-between;color:#27675c;font-weight:700;border-bottom:2px solid;padding-bottom:.8rem;letter-spacing:.06em}
h1{font:600 clamp(1.8rem,5vw,3.6rem)/1.1 system-ui;margin:.7em 0}
main{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(260px,100%),1fr));gap:1rem;margin:2rem 0}
article{display:flex;flex-direction:column;padding:1.2rem;background:white;border-radius:.6rem;box-shadow:0 1px 4px #19352d13}
article b{margin-bottom:1.2rem}small{color:#536260}pre,code{font:14px/1.55 ui-monospace,monospace;overflow-wrap:anywhere;white-space:pre-wrap}
pre{background:#e7ebe6;padding:1rem;border-radius:.5rem}article code{margin-bottom:.6rem;flex:1;font-size:16px}
.tile{background:repeating-conic-gradient(#dadfda 0 25%,#f3f4f0 0 50%) 0 / 20px 20px;border-radius:.4rem;overflow:hidden;margin-bottom:1rem}
.tile span{display:block;height:140px}
</style><header><span>CX &nbsp; / &nbsp; SCENARIO</span><span>)html";
    page << html(report.at("status").get<string>()) << "</span></header><h1>"
         << html(report.at("name")) << "</h1><code>" << html(report.at("expression"))
         << "</code><main>";
    auto card = [&](const string &name, const Json &obs) {
        page << "<article><b>" << html(name) << "</b>";
        if (obs.is_object() && obs.contains("actual")) {
            auto &v = obs.at("actual");
            page << rgba(v) << "<code>" << html(v.dump()) << "</code>";
        } else
            page << "<code>Unavailable</code>";
        if (obs.is_object())
            page << "<small>" << html(obs.value("status", "")) << " &nbsp; "
                 << html(obs.value("program", "").substr(0, 12)) << "</small>";
        page << "</article>";
    };
    card("Prior observation", report.at("reference"));
    card("Current trial", report.at("current"));
    if (report.contains("expected"))
        card("Required value",
             Json{{"actual", report.at("expected")}, {"status", "Independent criterion"}});
    page << "</main><p>Full build &nbsp; <b>" << html(report.at("fullBuild").at("status"))
         << "</b> &nbsp; · &nbsp; Direct calls &nbsp; <b>" << html(report.at("bindingVerdict"))
         << "</b></p>";
    if (report.contains("reason"))
        page << "<pre>" << html(report.at("reason")) << "</pre>";
    if (report.at("fullBuild").contains("reason"))
        page << "<pre>" << html(report.at("fullBuild").at("reason")) << "</pre>";
    page << "<p>Trial snapshot &nbsp; <code>" << html(report.at("snapshot"))
         << "</code></p><details><summary>Evidence and coverage</summary><pre>"
         << html(report.dump(2, ' ', false, Json::error_handler_t::replace))
         << "</pre></details></html>";
    write(dest, page.str());
}
void refresh_trial(const Tree &tree, const Path &trial) {
    if (!fs::exists(trial))
        fs::create_directories(trial);
    if (fs::exists(trial / "cx.toml")) {
        for (auto &[key, _] : snapshot(trial))
            if (!tree.contains(key))
                fs::remove(local(trial, key, "trial file"));
    }
    for (auto &[key, data] : tree) {
        auto f = local(trial, key, "trial input");
        if (!fs::is_regular_file(f) || read(f) != data)
            write(f, data);
    }
}
} // namespace

Json preview_call(const Options &o, const Path &root, const Json &overlay, const Path &trial) {
    auto start = std::chrono::steady_clock::now();
    auto folder = scenario_directory(root, o.label);
    auto spec = read_packet(folder / "scenario.json");
    check_scenario(spec);
    if (spec.at("name") != o.label)
        fail("scenario", "scenario name does not match this location");
    Project project(root);
    string package = spec.at("package");
    if (!project.dirs.contains(package))
        fail("scenario", "required package not available: " + package);
    auto contract = hash(spec.dump());
    if (!o.trusted_digest.empty() && o.trusted_digest != contract)
        fail("stale", "scenario contract changed after authorization");
    auto pkg = project.dirs.at(package);
    auto src = snapshot(root);
    auto edited = apply_overlay(root, src, overlay, true);
    Json prior = nullptr, exchange = scenario_reference(folder, spec);
    if (exchange.is_object())
        prior = exchange.at("observation");
    if (o.action == "verify" && prior.is_null())
        fail("scenario", "verify requires a reference imported with evidence");
    if (prior.is_null()) {
        auto history = scenario_history(folder, spec);
        if (!history.empty())
            prior = shareable(history.back());
    }
    Json report = {{"format", "cx-scenario-preview/1"},
                   {"name", o.label},
                   {"contractId", contract},
                   {"expression", spec.at("expression")},
                   {"workspace", hash(digests(src).dump())},
                   {"edited", modified(src, edited)},
                   {"reference", prior},
                   {"referenceOrigin", exchange.is_object() ? "imported"
                                       : prior.is_object()  ? "history"
                                                            : "none"},
                   {"current", nullptr},
                   {"status", "not-run"},
                   {"ok", false},
                   {"bindingVerdict", "unverified"},
                   {"fullBuild", {{"status", "not-run"}}},
                   {"inputs", Json::object()},
                   {"sandbox", true},
                   {"published", false}};
    if (spec.contains("expected"))
        report["expected"] = spec.at("expected");
    auto inputs = spec.value("inputs", Json::object());
    // snapshot() intentionally covers project inputs rather than every data
    // format. Retain each explicitly pinned sample independently, including
    // absence when an imported attachment supplies the trial's bytes.
    Json sample_states = Json::object();
    Strings unavailable;
    for (auto &[name, digest] : inputs.items()) {
        auto file = sample_path(pkg, name);
        auto key = u8(file.lexically_relative(root));
        auto state = fs::symlink_status(file);
        sample_states[name] = {{"type", static_cast<int>(state.type())}};
        if (fs::is_regular_file(state)) {
            if (fs::file_size(file) > 256 * 1024 * 1024)
                fail("scenario", "sample exceeds snapshot capacity: " + name);
            if (!edited.contains(key))
                edited[key] = read(file);
            auto observed = hash(edited.at(key));
            sample_states[name]["sha256"] = observed;
            if (observed != digest.get<string>()) {
                report["inputs"][name] = "mismatch";
                unavailable.push_back(name);
            } else
                report["inputs"][name] = "workspace";
        } else if (!fs::exists(state) && exchange.is_object() &&
                   exchange.at("attachments").contains(name)) {
            edited[key] = decode(exchange.at("attachments").at(name).get_ref<const string &>());
            report["inputs"][name] = "attached";
        } else {
            report["inputs"][name] = fs::exists(state) ? "mismatch" : "missing";
            unavailable.push_back(name);
        }
    }
    report["snapshot"] = hash(Json::array({digests(edited), contract}).dump());
    if (!unavailable.empty()) {
        report["reason"] = "Required sample missing or changed: " + join(unavailable, ", ");
        return report;
    }
    refresh_trial(edited, trial);
    stage_packages(root / ".cx/store", trial);
    auto desc = trial / ".cx/scenarios" / o.label / "scenario.json";
    write(desc, spec.dump(2) + "\n");
    Options preview = o;
    preview.json = preview.isolated = preview.offline = true;
    if (!preview.timeout)
        preview.timeout = 15;
    auto args = forward(preview, "scenario");
    auto res = run_process(this_exe(), args, trial);
    auto candidate = Json::parse(res.out, nullptr, false);
    auto reason = [&](const internal::ProcessResult &row) {
        auto detail = trim(row.err);
        return detail.substr(detail.size() > 12288 ? detail.size() - 12288 : 0);
    };
    if (!candidate.is_object() || candidate.value("contractId", "") != contract) {
        report["reason"] =
            res.err.empty() ? "No current observation for the requested contract" : reason(res);
        report["stage"] = "evaluate";
    } else {
        report["current"] = shareable(candidate);
        report["current"]["omitted"] = candidate.value("omitted", Json::array());
        report["status"] = candidate.at("status");
        bool success = res.status == 0;
        if (o.action == "verify")
            success = success && candidate.at("status") == "passed" && spec.contains("expected");
        if (prior.is_object()) {
            auto delta = call_delta(prior, candidate);
            report["bindingVerdict"] = delta.at("bindingVerdict");
            report["delta"] = std::move(delta);
            bool same = prior.contains("actual") && candidate.contains("actual") &&
                        prior.at("actual") == candidate.at("actual") &&
                        prior.at("status") == candidate.at("status") &&
                        prior.value("constant", Json(nullptr)) ==
                            candidate.value("constant", Json(nullptr)) &&
                        prior.at("exitCode") == candidate.at("exitCode");
            report["matchesObservation"] = same;
            report["failureReproduced"] = same && prior.at("status") == "failed";
            if (o.reproduce)
                success = report.at("failureReproduced").get<bool>();
        }
        report["ok"] = success;
        if (!success && !candidate.contains("actual"))
            report["reason"] = "The process did not produce a value (exit " +
                               candidate.at("exitCode").dump() + ")";
        if (o.action == "verify" && !o.reproduce && !spec.contains("expected"))
            report["reason"] = "Verification needs an independent expected value";
    }
    if (o.full) {
        Options all;
        all.command = "build";
        all.workspace = project.multi;
        all.compiler =
            spec.value("defaultCompiler", false) ? "" : spec.at("compiler").get<string>();
        all.target = spec.at("target");
        all.cpp = spec.value("defaultCpp", false) ? 0 : spec.at("cpp").get<int>();
        all.allow_tools = o.allow_tools;
        all.isolated = all.offline = true;
        all.locked = o.locked;
        all.jobs = o.jobs;
        all.release = spec.value("release", false);
        all.strict = spec.value("strict", false);
        all.ubsan = spec.value("ubsan", false);
        all.asan = spec.value("asan", false);
        all.tsan = spec.value("tsan", false);
        all.experiment = spec.value("experiment", "");
        all.features = spec.value("features", Strings{});
        if (!all.features.empty() && all.workspace) {
            report["fullBuild"] = {
                {"status", "not-run"},
                {"reason", "cannot apply a member feature override to every workspace member"}};
            report["ok"] = false;
        } else {
            auto build = forward(all, "build");
            if (spec.value("preview", false))
                build.insert(build.begin(), "+preview");
            auto check = run_process(this_exe(), build, trial);
            report["fullBuild"] = {{"status", check.status ? "failed" : "passed"},
                                   {"exitCode", check.status},
                                   {"scope", project.multi ? "workspace" : "package"}};
            if (check.status) {
                report["fullBuild"]["reason"] = reason(check);
                report["ok"] = false;
            }
        }
    }
    Strings changed_samples;
    for (const auto &[name, before] : sample_states.items()) {
        try {
            auto file = sample_path(pkg, name);
            auto state = fs::symlink_status(file);
            bool changed = before.at("type") != static_cast<int>(state.type());
            if (!changed && fs::is_regular_file(state)) {
                auto bytes = fs::file_size(file);
                changed = bytes > 256 * 1024 * 1024 ||
                          bounded_file_hash(file, bytes) != before.at("sha256").get<string>();
            }
            if (changed)
                changed_samples.push_back(name);
        } catch (const std::exception &) {
            // Removed, unreadable, redirected or concurrently growing samples
            // must never leave an otherwise successful trial looking current.
            changed_samples.push_back(name);
        }
    }
    if (!changed_samples.empty() || snapshot(root) != src ||
        read_packet(folder / "scenario.json") != spec) {
        report["stale"] = true;
        report["ok"] = false;
        if (report.contains("failureReproduced"))
            report["failureReproduced"] = false;
        report["reason"] = changed_samples.empty()
                               ? "Workspace or contract changed while evaluating this snapshot. "
                                 "Refresh the preview."
                               : "Pinned sample changed while evaluating this snapshot: " +
                                     join(changed_samples, ", ") + ". Refresh the preview.";
    } else
        report["stale"] = false;
    report["elapsedMs"] =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return report;
}
int preview_command(const Options &o, const Path &root) {
    if (!o.expected.empty() || !o.arg.empty() || !o.modules.empty() || !o.evaluation.empty() ||
        o.tolerance_explicit)
        fail("scenario", "a trial cannot replace the recorded call or its criterion");
    if (!o.out.empty() && (fs::exists(path(o.out)) || fs::is_symlink(path(o.out))))
        fail("scenario", "use a new HTML output file");
    Temp tmp;
    auto result = preview_call(o, root, load_overlay(o.overlay), tmp.dir / "trial");
    if (!o.out.empty())
        render(result, fs::absolute(path(o.out)));
    if (o.json)
        std::cout << result.dump(2, ' ', false, Json::error_handler_t::replace) << "\n";
    else {
        auto value = [](const Json &r) {
            return r.is_object() && r.contains("actual") ? r.at("actual").dump()
                                                         : string("unavailable");
        };
        std::cout << "Previous  " << value(result.at("reference")) << "\nCurrent   "
             << value(result.at("current")) << "  (" << result.at("status").get<string>() << ")\n";
        if (result.contains("expected"))
            std::cout << "Expected  " << result.at("expected").dump() << "\n";
        std::cout << "Bindings  " << result.at("bindingVerdict").get<string>() << "\nFull      "
             << result.at("fullBuild").at("status").get<string>() << "\n";
        if (result.contains("reason"))
            std::cerr << result.at("reason").get<string>() << "\n";
        if (o.reproduce)
            std::cout << "Reproduced  " << (result.value("failureReproduced", false) ? "yes" : "no")
                 << "\n";
    }
    return result.at("ok").get<bool>() ? 0 : 1;
}
} // namespace cx
