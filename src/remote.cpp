#include "remote.hpp"
#ifdef _WIN32
#include "windows.hpp"
#endif
#include "snapshot.hpp"
#include "boundary.hpp"
#include "output.hpp"
#include "sdk.hpp"
#include <openssl/evp.h>
#include <algorithm>
#include <regex>

namespace cx {
namespace {
constexpr size_t artifact_limit = 8 * 1024 * 1024;
constexpr size_t request_limit = 32 * 1024;
string encode_payload(const string &raw) {
    string value(4 * ((raw.size() + 2) / 3) + 1, '\0');
    int n = EVP_EncodeBlock(reinterpret_cast<unsigned char *>(value.data()),
                            reinterpret_cast<const unsigned char *>(raw.data()),
                            static_cast<int>(raw.size()));
    if (n < 0)
        fail("remote", "payload encoding failed");
    value.resize(n);
    return value;
}
string decode_payload(const string &encoded) {
    if (encoded.empty() || encoded.size() % 4 || encoded.size() > ((artifact_limit + 2) / 3) * 4)
        fail("remote", "invalid artifact encoding or size");
    string raw(encoded.size() / 4 * 3, '\0');
    int n = EVP_DecodeBlock(reinterpret_cast<unsigned char *>(raw.data()),
                            reinterpret_cast<const unsigned char *>(encoded.data()),
                            static_cast<int>(encoded.size()));
    n -= encoded.ends_with("==") ? 2 : encoded.ends_with("=") ? 1 : 0;
    if (n < 0 || size_t(n) > artifact_limit)
        fail("remote", "bad artifact size");
    raw.resize(n);
    if (encode_payload(raw) != encoded)
        fail("remote", "bad artifact encoding");
    return raw;
}
void validate_word(const string &value, bool feature = false) {
    static const std::regex name("[A-Za-z0-9_][a-zA-Z0-9_.-]{0,119}");
    static const std::regex setting("[A-Za-z0-9_][a-zA-Z0-9_.-]{0,119}(=(true|false))?");
    if (!std::regex_match(value, feature ? setting : name))
        fail("arguments", "invalid remote selector");
}
Tree checkout(const Path &root) {
    // Only local files enter the isolated worker. Send a single aggregate
    // digest to the transport, never a source tree, paths or the environment.
    Tree result;
    size_t total = 0;
    for (auto it = fs::recursive_directory_iterator(root); it != fs::recursive_directory_iterator();
         ++it) {
        auto name = u8(it->path().filename());
        if (name.empty() || name[0] == '.' || name == "build" || name == "out" ||
            name == "target" || name == "node_modules") {
            it.disable_recursion_pending();
            continue;
        }
        if (fs::is_symlink(it->path()))
            fail("remote", "symlink in remote input selection");
        if (it->is_directory())
            continue;
        if (!it->is_regular_file())
            fail("remote", "non-regular input");
        auto size = it->file_size();
        if (size > 512 * 1024 * 1024 - total || result.size() >= 80000)
            fail("remote", "remote input selection exceeds 512 MiB or 80000 files");
        total += size;
        result.emplace(u8(it->path().lexically_relative(root)), read(it->path()));
    }
    if (!result.contains("cx.toml") || !result.contains("cx.lock"))
        fail("locked", "remote actions need cx.toml and cx.lock in both workspaces");
    return result;
}
string fingerprint(const Tree &tree) { return hash(digests(tree).dump()); }
Json make_request(const Project &p, const Options &o, const Tree &tree) {
    auto target = o.target.empty() ? host().id : o.target;
    if (!o.out.empty() && o.action != "build")
        fail("arguments", "--out requires remote build");
    return {{"format", "cx-remote-request/1"},
            {"action", o.action},
            {"inputs", fingerprint(tree)},
            {"lockSha256", hash(tree.at("cx.lock"))},
            {"target", target},
            {"workspace", o.workspace},
            {"package", o.workspace           ? ""
                        : !o.selector.empty() ? o.selector
                                              : p.current},
            {"compiler", o.compiler},
            {"cpp", o.cpp},
            {"experiment", o.experiment},
            {"features", o.features},
            {"strict", o.strict},
            {"release", o.release},
            {"tools", o.allow_tools},
            {"artifacts", !o.out.empty()},
            {"preview", o.channel_preview}};
}
Options select(const Json &req, const Options &permissions) {
    static const std::set<string> fields = {"format",  "action",     "inputs",    "lockSha256",
                                            "target",  "workspace",  "package",   "compiler",
                                            "cpp",     "experiment", "features",  "strict",
                                            "release", "tools",      "artifacts", "preview"};
    if (!req.is_object() || req.value("format", "") != "cx-remote-request/1" ||
        req.size() != fields.size())
        fail("arguments", "expected one cx-remote-request/1 object");
    for (const auto &name : fields)
        if (!req.contains(name))
            fail("arguments", "missing remote request field " + name);
    Options o;
    o.command = req.at("action");
    if (o.command != "build" && o.command != "check" && o.command != "test")
        fail("permission", "worker action not permitted");
    o.target = req.at("target");
    if (o.target != host().id)
        fail("target", "select a worker running the requested target");
    o.workspace = req.at("workspace");
    o.selector = req.at("package");
    if (o.workspace != o.selector.empty())
        fail("arguments", "select a package or workspace");
    if (!o.selector.empty())
        validate_word(o.selector);
    o.compiler = req.at("compiler");
    if (!o.compiler.empty() && o.compiler != "clang" && o.compiler != "gcc" && o.compiler != "cxc")
        fail("arguments", "unsupported remote compiler");
    if (!req.at("cpp").is_number_integer() ||
        (req.at("cpp") != 0 && req.at("cpp") != 23 && req.at("cpp") != 26 && req.at("cpp") != 29))
        fail("arguments", "unsupported remote C++ mode");
    o.cpp = req.at("cpp");
    o.experiment = req.at("experiment");
    if (!o.experiment.empty())
        validate_word(o.experiment);
    o.features = req.at("features").get<Strings>();
    for (auto &s : o.features)
        validate_word(s, true);
    o.strict = req.at("strict");
    o.release = req.at("release");
    o.allow_tools = req.at("tools");
    o.channel_preview = req.at("preview");
    o.ci_artifacts = req.at("artifacts");
    o.isolated = o.locked = o.offline = o.json = true;
    o.jobs = permissions.jobs ? permissions.jobs : 2;
    o.timeout = permissions.timeout ? permissions.timeout : 180;
    if (!permissions.allow_build)
        fail("permission", "worker compilation requires --allow-build");
    if (o.command == "test" && !permissions.allow_tests)
        fail("permission", "test execution requires worker --allow-tests");
    if (o.allow_tools && !permissions.allow_tools)
        fail("permission", "generation requires worker --allow-tools");
    if (o.ci_artifacts && (o.command != "build" || !permissions.ci_artifacts))
        fail("permission", "artifact transfer requires worker --allow-artifacts for a build");
    return o;
}

#ifndef _WIN32
Result isolated(const Path &dir, const Path &cache, const Path &tmp, const Options &o) {
    fs::create_directories(dir / ".cx");
    fs::create_directories(tmp);
    auto args = forward(o, o.command);
    if (o.channel_preview)
        args.insert(args.begin(), "+preview");
    args.emplace_back("--json");
    Strings box = {"--kill-after=2s",
                   std::to_string(o.timeout) + "s",
                   u8(tool("bwrap")),
                   "--die-with-parent",
                   "--unshare-all",
                   "--new-session",
                   "--clearenv",
                   "--setenv",
                   "LC_ALL",
                   "C.UTF-8",
                   "--setenv",
                   "PATH",
                   "/usr/bin:/bin",
                   "--setenv",
                   "HOME",
                   "/tmp",
                   "--ro-bind",
                   "/usr",
                   "/usr",
                   "--proc",
                   "/proc",
                   "--dev",
                   "/dev",
                   "--bind",
                   u8(tmp),
                   "/tmp"};
    for (auto name : {"/lib", "/lib64", "/bin", "/etc/ld.so.cache"})
        if (fs::exists(name))
            box.insert(box.end(), {"--ro-bind", name, name});
    auto exe = this_exe();
    box.insert(box.end(), {"--ro-bind", u8(exe), "/opt/cx/bin/cx"});
    auto root = exe.parent_path().parent_path();
    // The worker mounts only its own installed compiler. Never accept a path
    // or an environment override from a remote request.
    for (const auto &location : {root / "lib/cxc", root / "cxc"}) {
        if (!fs::is_regular_file(location / "bin/cxc"))
            continue;
        auto sdk = fs::canonical(location);
        box.insert(box.end(), {"--ro-bind", u8(sdk), "/opt/cx/lib/cxc"});
        if (fs::is_directory(sdk / "lib64"))
            box.insert(box.end(), {"--setenv", "LD_LIBRARY_PATH", "/opt/cx/lib/cxc/lib64"});
        break;
    }
    for (const auto &resource : {"support", "third_party/include"}) {
        auto installed = root / resource;
        if (fs::is_directory(installed))
            box.insert(box.end(), {"--ro-bind", u8(installed), "/opt/cx/" + string(resource)});
    }
    box.insert(box.end(), {"--ro-bind", u8(dir), "/workspace", "--bind", u8(cache),
                           "/workspace/.cx", "--chdir", "/workspace", "--", "/opt/cx/bin/cx"});
    box.insert(box.end(), args.begin(), args.end());
    return run_process(tool("timeout"), box, dir);
}

#endif
Json sanitized_diagnostics(const Json &rows, const string &prefix) {
    Json out = Json::array();
    for (auto &item : rows) {
        if (out.size() == 200)
            break;
        Json row = Json::object();
        for (auto key : {"severity", "code", "line", "column"})
            if (item.contains(key))
                row[key] = item.at(key);
        auto source = item.value("source", "");
        if (source.starts_with(prefix))
            row["file"] = source.substr(prefix.size());
        out.push_back(std::move(row));
    }
    return out;
}

int serve_one(const Options &permissions) {
    string message;
    char c;
    while (std::cin.get(c) && c != '\n') {
        if (message.size() >= request_limit)
            fail("arguments", "remote request exceeds 32 KiB");
        message.push_back(c);
    }
    auto req = Json::parse(message, nullptr, false);
    auto o = select(req, permissions);
    Project p(fs::current_path());
    auto files = checkout(p.root);
    if (req.at("inputs") != fingerprint(files) || req.at("lockSha256") != hash(files.at("cx.lock")))
        fail("stale", "provision this worker with the same checkout and lock first");
    auto state = local(p.root, ".cx/worker", "private worker state");
    fs::create_directories(state / ".cx");
    Lock exclusive(state / "request.lock");
#ifdef _WIN32
    auto args = forward(o, o.command);
    if (o.channel_preview)
        args.insert(args.begin(), "+preview");
    args.emplace_back("--json");
    Path dir;
    auto run = windows_worker(state, files, p.root / ".cx/store", dir, args, o.timeout);
    auto prefix = u8(dir) + "/";
    auto storage = dir / ".cx";
#else
    Temp tmp;
    auto dir = tmp.dir / "checkout";
    stage(files, dir);
    stage_packages(p.root / ".cx/store", state);
    auto run = isolated(dir, state / ".cx", tmp.dir / "scratch", o);
    string prefix = "/workspace/";
    auto storage = state / ".cx";
#endif
    auto data = Json::parse(run.out, nullptr, false);
    if (!data.is_object()) {
        if (verbose)
            cerr << run.err;
        fail("remote",
             run.status == 124 ? "worker timed out" : "worker could not start the isolated build");
    }
    Json output = {{"format", "cx-remote-result/1"},
                   {"requestSha256", hash(req.dump())},
                   {"inputs", req.at("inputs")},
                   {"lockSha256", req.at("lockSha256")},
                   {"action", o.command},
                   {"exitCode", run.status},
                   {"status", run.status ? "failed" : "passed"},
                   {"ok", !run.status},
                   {"worker",
                    {{"host", host().id},
                     {"jobs", o.jobs},
                     {"timeoutSeconds", o.timeout},
                     {"sdk", active_sdk()},
                     {"network", false}}},
                   {"artifacts", Json::object()}};
    for (auto field : {"compiler", "timings", "compiled", "cached", "failed", "passed", "skipped"})
        if (data.contains(field))
            output[field] = data.at(field);
    if (data.contains("cases")) {
        output["cases"] = Json::object();
        for (auto &[key, value] : data.at("cases").items())
            for (auto field :
                 {"status", "stdoutSha256", "stderrSha256", "contractId", "elapsedMs", "programId"})
                if (value.contains(field))
                    output["cases"][key][field] = value.at(field);
    }
    output["diagnostics"] = sanitized_diagnostics(data.value("diagnostics", Json::array()), prefix);
    if (verbose && run.status)
        cerr << run.err;
    if (data.contains("error")) {
        output["status"] = data.value("status", "failed");
        output["error"] = {{"code", data.at("error").value("code", "remote")}};
    }
    if (!run.status && o.command == "build") {
        size_t total = 0;
        for (auto &[name, value] : data.at("outputs").items()) {
            validate_word(name);
            string relative = value;
            auto allowed = prefix + ".cx/";
            if (!relative.starts_with(allowed))
                fail("remote", "untrusted artifact location");
            auto file = local(storage, relative.substr(allowed.size()), "worker output");
            auto &link = data.at("linkDetails").at(name);
            if (!fs::is_regular_file(file) ||
                file_hash(file) != link.at("outputSha256").get<string>())
                fail("integrity", "worker product changed before delivery");
            auto n = fs::file_size(file);
            Json receipt = {{"sha256", link.at("outputSha256")}, {"bytes", n}};
            if (o.ci_artifacts) {
                if (n > artifact_limit - total)
                    fail("remote", "output transfer exceeds 8 MiB");
                total += n;
                auto raw = read(file);
                if (raw.size() != n || hash(raw) != receipt.at("sha256").get<string>())
                    fail("integrity", "worker product changed during delivery");
                receipt["data"] = encode_payload(raw);
            }
            output["artifacts"][name] = std::move(receipt);
        }
    }
    if (checkout(p.root) != files)
        fail("stale", "worker inputs changed before completion");
    cout << json_text(output, true);
    return run.status ? 1 : 0;
}

void receive_artifacts(Json &message, const Options &o) {
    if (!message.contains("artifacts") || !message.at("artifacts").is_object())
        fail("remote", "missing worker artifact manifest");
    std::map<string, string> accepted;
    size_t total = 0;
    for (auto &[name, value] : message.at("artifacts").items()) {
        validate_word(name);
        if (!value.is_object() || !value.contains("bytes") || !value.contains("sha256"))
            fail("integrity", "malformed worker artifact");
        if (o.out.empty() || !message.at("ok").get<bool>()) {
            if (value.contains("data"))
                fail("permission", "unsolicited worker payload");
            continue;
        }
        auto raw = decode_payload(value.at("data").get_ref<const string &>());
        value.erase("data");
        total += raw.size();
        if (total > artifact_limit || value.at("bytes") != raw.size() ||
            hash(raw) != value.at("sha256").get<string>())
            fail("integrity", "worker artifact failed verification");
        accepted.emplace(name, std::move(raw));
    }
    if (accepted.empty())
        return;
    auto dest = fs::absolute(path(o.out));
    if (fs::exists(dest) || fs::is_symlink(dest))
        fail("remote", "choose a new artifact directory");
    fs::create_directories(dest.parent_path());
    auto staging = dest.parent_path() / (".cx-import-" + nonce());
    if (!fs::create_directory(staging))
        fail("remote", "cannot stage verified artifacts");
    try {
        for (auto &[name, data] : accepted)
            write(local(staging, name, "artifact"), data);
        fs::rename(staging, dest);
    } catch (...) {
        std::error_code ec;
        fs::remove_all(staging, ec);
        throw;
    }
    message["saved"] = u8(dest);
}
} // namespace

int remote_command(const Options &o) {
    if (o.command == "worker")
        return serve_one(o);
    Project p(fs::current_path());
    auto files = checkout(p.root);
    auto request = make_request(p, o, files);
    auto line = json_text(request, true);
    if (line.size() > request_limit)
        fail("arguments", "remote request exceeds 32 KiB");
    if (o.dry) {
        cout << json_text(request);
        return 0;
    }
    if (o.source.empty() || !path(o.source).is_absolute() || !fs::is_regular_file(path(o.source)))
        fail("permission", "provide a trusted transport executable via --via /absolute/path");
    if (!o.out.empty() && (fs::exists(path(o.out)) || fs::is_symlink(path(o.out))))
        fail("remote", "choose a new artifact directory");
#ifdef _WIN32
    auto result =
        run_input(this_exe(),
                  {"__winjob", std::to_string(o.timeout ? o.timeout : 210), "host", "-", o.source},
                  p.root, line);
#else
    auto result =
        run_input(tool("timeout"),
                  {"--kill-after=2s", std::to_string(o.timeout ? o.timeout : 210) + "s", o.source},
                  p.root, line);
#endif
    if (verbose)
        cerr << result.err;
    if (result.status == 124)
        fail("remote", "transport timed out");
    auto response = Json::parse(result.out, nullptr, false);
    if (!response.is_object())
        fail("remote", "no valid response from the worker transport");
    if (response.value("format", "") == "cx-error/1" && result.status) {
        auto &e = response.at("error");
        fail(e.value("code", "remote"), e.value("message", "worker rejected the request"));
    }
    if (response.value("format", "") != "cx-remote-result/1" ||
        response.at("requestSha256") != hash(request.dump()) ||
        response.at("inputs") != request.at("inputs") ||
        response.at("lockSha256") != request.at("lockSha256") ||
        response.at("action") != o.action || response.at("ok") != (result.status == 0) ||
        response.at("ok") != (response.at("exitCode") == 0))
        fail("integrity", "invalid response or result from a different request");
    if (checkout(p.root) != files)
        fail("stale", "inputs changed during remote execution");
    receive_artifacts(response, o);
    if (o.json)
        cout << json_text(response);
    else
        cout << "Remote " << o.action << "  " << response.value("status", "") << "  "
             << response.at("requestSha256").get<string>().substr(0, 16) << "\n";
    return result.status ? 1 : 0;
}
} // namespace cx
