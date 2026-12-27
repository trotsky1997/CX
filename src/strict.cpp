#include "safety.hpp"
#include <iostream>
#include "diagnostic.hpp"
#include "cppfront.hpp"
#include "output.hpp"
#include <algorithm>
#include <limits>
#include <mutex>
#include <sstream>
#include <tuple>

namespace cx {
struct SafetySession {
    struct Unit {
        string id;
        Path file, cwd, report;
    };
    std::map<string, string> modes;
    Json settings = Json::object();
    std::map<string, Path> roots;
    Json compiler;
    std::mutex guard;
    std::map<string, Unit> units;
    std::shared_ptr<Temp> capture;
    Cpp2Maps cpp2;
    std::map<Path, Path> spellings;
};

// Keep source maps local to the current build. A compiler error must never
// cause a lookup of a sidecar file selected by the error message itself.
void register_cpp2(const Options &opt, const Cpp2Translation &result, const Path &cwd) {
    if (!opt.verifier)
        fail("safety", "Cpp2 source registration requires a strict compiler session");
    auto &session = *opt.verifier;
    std::lock_guard lock(session.guard);
    for (const auto &[file, map] : result.locations) {
        auto canonical = fs::canonical(file);
        session.cpp2.insert_or_assign(canonical, map);
        for (const auto &key : {file.lexically_normal(), file.lexically_relative(cwd)}) {
            if (key.empty())
                continue;
            auto [entry, inserted] = session.spellings.emplace(key, canonical);
            // Never guess across ambiguous relative working directories.
            if (!inserted && entry->second != canonical)
                entry->second.clear();
        }
    }
}

namespace {
const Cpp2SourceMap *lookup_map(const SafetySession &session, const Path &file) {
    auto key = file.lexically_normal();
    auto spelling = session.spellings.find(key);
    auto found = session.cpp2.find(spelling == session.spellings.end() ? key : spelling->second);
    return found == session.cpp2.end() ? nullptr : &found->second;
}

bool map_position(const SafetySession &session, Json &position, const char *field) {
    if (!position.is_object() || !position.contains(field) || !position.at(field).is_string() ||
        !position.contains("line") || !position.at("line").is_number_integer())
        return false;
    auto map = lookup_map(session, path(position.at(field).get<string>()));
    if (!map)
        return false;
    auto line = map->lines.find(position.at("line").get<unsigned>());
    if (line == map->lines.end())
        return false;
    // The emitter knows the physical source line. Its generated column may
    // describe inserted tokens, so expose that column only on the C++ location.
    position["generatedLocation"] = Json{{"file", position.at(field)},
                                         {"line", position.at("line")},
                                         {"column", position.value("column", 0)}};
    position[field] = u8(map->source);
    position["line"] = line->second;
    position["column"] = 1;
    position["locationPrecision"] = "line";
    return true;
}

void map_row(const SafetySession &session, Json &row) {
    if (session.cpp2.empty())
        return;
    if (map_position(session, row, "source")) {
        row.erase("endLine");
        row.erase("endColumn");
        row.erase("excerpt");
        row.erase("actions");
        row.erase("fixits");
        row["columnUnit"] = "line";
        auto file = path(row.at("source").get<string>());
        auto map = lookup_map(session, path(row.at("generatedLocation").at("file").get<string>()));
        if (map && fs::is_regular_file(file) && fs::file_size(file) <= 8 * 1024 * 1024) {
            auto source = read(file);
            if (hash(source) == map->source_hash) {
                std::istringstream lines(source);
                string line;
                for (auto n = 1u; n <= row.at("line").get<unsigned>() && std::getline(lines, line);
                     ++n)
                    if (n == row.at("line").get<unsigned>() && line.size() <= 2048)
                        row["excerpt"] = line;
            }
        }
    }
    if (row.contains("instantiation"))
        map_row(session, row.at("instantiation"));
    if (row.contains("operation") && row.at("operation").contains("argument")) {
        auto &arg = row.at("operation").at("argument");
        map_row(session, arg);
        if (arg.contains("declaration"))
            map_row(session, arg.at("declaration"));
    }
    if (row.contains("fact") && row.at("fact").contains("declaration"))
        map_row(session, row.at("fact").at("declaration"));
    for (auto name : {"use", "origin", "invalidation"})
        if (row.contains(name))
            map_position(session, row.at(name), "file");
}

string location_prefix(const Json &row) {
    return row.value("source", "") + ":" + std::to_string(row.value("line", 0)) + ":" +
           std::to_string(row.value("column", 0)) + ":";
}

void map_error(const SafetySession &session, internal::Failure &error) {
    if (session.cpp2.empty() || !error.diagnostics.empty() ||
        (error.code != "compiler" && error.code != "precompile"))
        return;
    string raw = error.what();
    if (raw.size() > 4 * 1024 * 1024)
        return;
    auto rows = compiler_messages(raw);
    std::map<string, string> changes;
    for (auto &row : rows) {
        auto old = location_prefix(row);
        map_row(session, row);
        if (row.contains("generatedLocation"))
            changes.emplace(std::move(old), location_prefix(row));
    }
    if (changes.empty())
        return;
    std::istringstream stream(raw);
    string line, message;
    while (std::getline(stream, line)) {
        // Only map a complete position at the start of a diagnostic.
        auto next = changes.upper_bound(line);
        if (next != changes.begin()) {
            --next;
            if (line.starts_with(next->first))
                line.replace(0, next->first.size(), next->second);
        }
        message += line + '\n';
    }
    internal::Failure mapped(error.code, trim(message));
    mapped.evidence = std::move(error.evidence);
    mapped.diagnostics = std::move(rows);
    error = std::move(mapped);
}

struct Diagnostic {
    const char *code;
    const char *category;
    const char *suggestion;
};
const Diagnostic catalogue[] = {
    {"CX1001", "allocation", "Use a value, container or std::make_unique."},
    {"CX1002", "allocation", "Keep the allocation in an owner and let RAII release it."},
    {"CX1003", "pointer_deref", "Accept a reference or a checked view with a valid owner."},
    {"CX1004", "pointer_arithmetic", "Use an iterator or a bounded range."},
    {"CX1005", "cast", "Preserve qualifiers and use a checked conversion or std::bit_cast."},
    {"CX1006", "raw_memory", "Use a bounded copy between ranges of live objects."},
    {"CX1007", "union", "Use std::variant and std::visit."},
    {"CX1008", "asm", "Isolate assembly in an audited platform adapter."},
    {"CX1009", "variadic", "Use a typed parameter pack."},
    {"CX1010", "unsafe_call", "Satisfy the callee preconditions in a reviewed wrapper."},
    {"CX1011", "ffi", "Expose a checked wrapper for the foreign or legacy API."},
    {"CX1012", "conversion", "Use an explicit named conversion with a range check."},
    {"CX1013", "control_flow", "Use structured control flow."},
    {"CX1014", "indirect_call", "Use a callable with a known contract."},
    {"CX1015", "concurrency", "Transfer owned data or use a synchronized object."},
    {"CX1016", "concurrency", "Avoid shared mutable state or use an appropriate atomic."},
    {"CX1100", "policy", "Use a verified interface without unsafe code."},
    {"CX1101", "policy", "Use a recognized capability name."},
    {"CX1102", "policy", "Specify the exact capability required by the operation."},
    {"CX1103", "policy", "Use one unsafe attribute per compound statement or function."},
    {"CX1104", "policy", "Replace or verify the legacy dependency."},
    {"CX1105", "policy", "Reduce the number of distinct unsafe regions."},
    {"CX1106", "policy", "Explain the safety preconditions with a SAFETY comment."},
    {"CX1107", "policy", "Have the new region independently reviewed against the baseline."},
    {"CX1108", "policy", "Request review of this exact region and its source."},
    {"CX1109", "policy", "Restore the reviewed compiler policy or request a new review."},
    {"CX1110", "policy", "Remove the source remapping or local suppression of safety checks."},
    {"CX2001", "borrow", "Finish using the first reference before creating a conflicting borrow."},
    {"CX2002", "move", "Reinitialize the owner or use the value before transferring ownership."},
    {"CX2003", "lifetime", "Copy the element or borrow it again after mutating the container."},
    {"CX2004", "lifetime",
     "Return an owning value or borrow from an input with a sufficient lifetime."},
    {"CX2005", "nullable", "Test the value before dereferencing it, or use checked access."},
    {"CX2006", "escape", "Capture owned values instead of escaping local references."},
    {"CX2007", "initialization", "Initialize the value on every reachable path before reading it."},
    {"CX2008", "borrow", "Finish using the borrow before modifying the owner."},
    {"CX2009", "lifetime", "Use a single owner and stop using aliases when storage is released."},
    {"CX2010", "nullable", "Provide live storage or guard the pointer before dereferencing it."},
    {"CX2011", "contract",
     "Describe every possible return source with one-based parameter indexes."},
    {"CX2099", "analysis", "Split this function into smaller verifiable functions."},
    {"CX3001", "bounds", "Keep the index below the array extent."},
    {"CX3002", "bounds", "Pass an explicit bound with the storage."},
    {"CX3003", "bounds", "Use a checked access such as .at() or a proven constant index."},
    {"CX3004", "arithmetic", "Use a nonzero integer divisor."},
    {"CX3005", "arithmetic", "Check division by zero and signed minimum divided by negative one."},
    {"CX3006", "arithmetic", "Choose a non-negative shift count below the promoted width."},
    {"CX3007", "arithmetic", "Use a checked shift operation."},
    {"CX3008", "arithmetic", "Use checked arithmetic or prove that the result is representable."},
    {"CX3009", "arithmetic", "Choose a wider type or a constant expression within range."},
    {"CX3010", "control_flow", "Return a value or terminate on every reachable path."},
};
Json advice(const string &code) {
    for (auto &r : catalogue)
        if (r.code == code)
            return {{"code", code},
                    {"category", r.category},
                    {"suggestions", Json::array({r.suggestion})}};
    return nullptr;
}
string requested(const Node &n) {
    auto s = n.cfg.value("safety", Json::object());
    bool requires_strict =
        n.cfg.contains("cppfront") || s.contains("guarantee") || s.contains("unsafe") ||
        s.contains("overflow") || s.contains("dependencies") || s.contains("audit") ||
        s.value("bounds", "") == "checked" || s.value("lifetime", "") == "enforced";
    string mode = s.value("mode", requires_strict ? "strict" : "legacy");
    if (mode == "legacy" && requires_strict)
        fail("safety", n.id + " combines legacy mode with a semantic safety policy");
    return mode;
}
bool force_roots(const Options &o) {
    return o.verified || o.portable || !o.safety_baseline.empty() ||
           (o.command == "safety" && !o.action.empty()) ||
           (o.strict && (o.command == "build" || o.command == "check" || o.command == "run" ||
                         o.command == "test" || o.command == "safety" || o.command == "ci" ||
                         o.command == "verify"));
}

Strings dependencies_of(const Node &node) {
    Strings result = node.deps;
    result.insert(result.end(), node.dev_deps.begin(), node.dev_deps.end());
    return result;
}

std::shared_ptr<SafetySession> configuration(const Plan &plan, const Options &opt) {
    auto session = std::make_shared<SafetySession>();
    for (const auto &[id, node] : plan.nodes) {
        bool root = std::find(plan.roots.begin(), plan.roots.end(), id) != plan.roots.end();
        auto mode = requested(node);
        if (root && force_roots(opt) && mode == "legacy")
            mode = "strict";
        if (root && opt.verified)
            mode = "verified";
        session->modes.emplace(id, mode);
        session->settings[id] = node.cfg.value("safety", Json::object());
    }
    // A declared dependency mode must be enforced on the dependency itself.
    // Reject attempts to label external objects or differently checked code.
    for (const auto &[id, node] : plan.nodes) {
        auto policy = session->settings.at(id).value("dependencies", Json::object());
        auto dependencies = dependencies_of(node);
        for (auto &[alias, entry] : policy.items()) {
            auto it = std::find_if(dependencies.begin(), dependencies.end(), [&](const string &x) {
                return x == alias || plan.nodes.at(x).alias == alias;
            });
            if (it == dependencies.end()) {
                // An inactive development dependency has no code in this action.
                if (node.cfg.value("devDependencies", Json::object()).contains(alias))
                    continue;
                fail("safety", id + " has no dependency " + alias);
            }
            auto &mode = session->modes.at(*it);
            if (mode != entry.at("mode").get<string>())
                fail("safety", alias + " is " + mode + " and cannot be relabeled " +
                                   entry.at("mode").get<string>());
        }
    }
    for (const auto &[id, mode] : session->modes) {
        if (mode == "legacy")
            continue;
        auto &node = plan.nodes.at(id);
        auto &settings = session->settings.at(id);
        settings["mode"] = mode;
        if (opt.portable)
            settings["guarantee"] = "portable";
        if (node.cfg.value("native", Json::object()).value("kind", "") == "prebuilt")
            fail("safety", "a prebuilt dependency cannot supply compiler safety evidence");
        if (mode == "verified") {
            if (settings.contains("unsafe") && settings.at("unsafe") != "forbid" && !opt.verified)
                fail("safety", "verified mode cannot permit unsafe grants");
            settings["unsafe"] = "forbid";
            for (auto &dependency : dependencies_of(node))
                if (session->modes.at(dependency) != "verified")
                    fail("safety", "[CX1104] verified package " + id +
                                       " requires verified dependency " + dependency);
        }
    }
    return session;
}
} // namespace

void remap_cpp2_diagnostics(const Options &opt, Json &rows) {
    if (!opt.verifier)
        return;
    auto &session = *opt.verifier;
    std::lock_guard lock(session.guard);
    if (!session.cpp2.empty())
        for (auto &row : rows)
            map_row(session, row);
}

void annotate_safety(Json &rows) {
    if (!rows.is_array())
        return;
    size_t last = rows.size();
    for (size_t i = 0; i < rows.size(); i++) {
        auto &row = rows[i];
        string message = row.value("message", ""), code = row.value("code", "");
        if (message.starts_with("[CX") && message.size() > 7 && message[7] == ']')
            code = message.substr(1, 6);
        auto facts = advice(code);
        Json use = row.value("use", Json{{"file", row.value("source", "")},
                                         {"line", row.value("line", 0)},
                                         {"column", row.value("column", 0)}});
        if (!facts.is_null()) {
            row.update(facts);
            row["use"] = use;
            last = i;
        } else if (last < rows.size() && row.value("severity", "") == "note") {
            if (message.starts_with("value or borrow originates here"))
                rows[last]["origin"] = use;
            if (message.starts_with("state changed here"))
                rows[last]["invalidation"] = use;
        } else
            last = rows.size();
    }
}

int explain_safety(const Options &o) {
    auto item = advice(o.arg);
    if (item.is_null())
        fail("arguments", "unknown CXC safety code " + o.arg);
    item["schema"] = 1;
    item["format"] = "cx-safety-explanation/1";
    if (o.json)
        std::cout << json_text(item);
    else
        std::cout << o.arg << "  " << item["category"].get<string>() << "\n"
             << item["suggestions"][0].get<string>() << "\n";
    return 0;
}

bool semantic_safety(const Plan &plan, const Options &opt) {
    return force_roots(opt) || std::any_of(plan.nodes.begin(), plan.nodes.end(), [](const auto &p) {
               return requested(p.second) != "legacy";
           });
}

Json describe_checks(const Plan &plan, const Options &opt) {
    auto config = configuration(plan, opt);
    Json evidence = {{"modes", config->modes},
                     {"semanticChecks", semantic_safety(plan, opt)},
                     {"completeMemorySafetyProof", false}};
    Json rules = Json::object();
    for (auto &[id, mode] : config->modes) {
        if (mode == "legacy")
            continue;
        const auto &cfg = config->settings.at(id);
        auto audit = cfg.value("audit", Json::object());
        // Keep local paths and free-form comments out of shareable CI reports.
        Json record = {{"mode", mode},
                       {"guarantee", cfg.value("guarantee", "native")},
                       {"unsafe", cfg.value("unsafe", "explicit")},
                       {"deny_new_unsafe",
                        !opt.safety_baseline.empty() || audit.value("deny_new_unsafe", false)},
                       {"require_safety_comment", audit.value("require_safety_comment", false)},
                       {"deny_unreviewed_unsafe", audit.value("deny_unreviewed_unsafe", false)}};
        if (audit.contains("max_unsafe_blocks"))
            record["max_unsafe_blocks"] = audit.at("max_unsafe_blocks");
        if (opt.safety_baseline.empty() && audit.contains("baseline")) {
            auto base =
                local(plan.root, audit.at("baseline").get<string>(), "safety.audit.baseline");
            if (fs::is_regular_file(base) && !fs::is_symlink(base))
                record["reviewSha256"] = file_hash(base);
        }
        rules[id] = std::move(record);
    }
    if (!rules.empty())
        evidence["rules"] = std::move(rules);
    return evidence;
}

bool enforce_safety(Strings &args, const Options &opt, const Compiler &cc, const Node &node) {
    if (!opt.verifier)
        return false;
    auto &s = *opt.verifier;
    auto it = s.modes.find(node.id);
    if (it == s.modes.end() || it->second == "legacy")
        return false;
    if (cc.family != "cxc")
        fail("safety", "the selected compiler cannot enforce the CXC safety profile");
    if (auto lang = std::find(args.begin(), args.end(), "-x");
        (lang != args.end() && lang + 1 != args.end() && lang[1] == "c") ||
        std::find(args.begin(), args.end(), "-std=c17") != args.end())
        fail("safety", node.id + " contains C source. Isolate it in a legacy dependency.");
    auto support = this_exe().parent_path().parent_path() / "support";
    if (fs::is_directory(support))
        args.insert(args.end(), {"-isystem", u8(support)});
    const auto &settings = s.settings.at(node.id);
    for (auto &a : args)
        if (a == "-w" || a == "-fwrapv" || a == "-Ofast" || a == "-ffast-math" ||
            a.starts_with("-U_GLIBCXX_ASSERTIONS") || a.starts_with("-D_GLIBCXX_ASSERTIONS") ||
            a.starts_with("-fcx-") || a == "-fno-threadsafe-statics")
            fail("safety", node.id + " has an incompatible safety override " + a);
    const auto kind = settings.value("unsafe", "explicit");
    args.emplace_back("-fcx-safety=" + (kind == "forbid" ? string("verified") : it->second));
    if (kind == "categorized")
        args.emplace_back("-fcx-unsafe-categories");
    if (settings.value("guarantee", "native") == "portable")
        args.emplace_back("-fcx-portable");
    // CXC owns the warning and trap policy. Keep the driver flags in one place.
    auto roots = s.roots.find(node.id);
    if (roots != s.roots.end())
        args.push_back("-fcx-legacy-roots=" + u8(roots->second));
    return s.capture != nullptr;
}

// Each frontend that can encounter an unsafe region must have its own
// stream. CXC opens a report for writing at the start of each invocation.
void attach_safety_report(Strings &args, const Options &opt, const Node &node, const Path &file,
                          const Path &cwd) {
    auto &s = *opt.verifier;
    string key = hash(Json::array({node.id, u8(file), u8(cwd), args}).dump());
    auto report = s.capture->dir / (key + ".jsonl");
    {
        std::lock_guard lock(s.guard);
        s.units.emplace(key, SafetySession::Unit{node.id, file, cwd, report});
    }
    args.emplace_back("-fcx-safety-report=" + u8(report));
}
namespace {
void legacy_paths(const Plan &plan, SafetySession &session) {
    for (auto &[id, m] : session.modes) {
        if (m == "legacy")
            continue;
        std::set<string> dirs;
        std::set<string> seen;
        auto walk = [&](auto &&self, const string &n) -> void {
            if (!seen.insert(n).second)
                return;
            const auto &node = plan.nodes.at(n);
            if (session.modes.at(n) == "legacy") {
                if (inside(node.dir, plan.nodes.at(id).dir))
                    fail("safety",
                         "legacy inclusions cannot cover the strict project's source tree");
                auto dir = u8(fs::weakly_canonical(node.dir));
                if (dir.find_first_of("\r\n") != string::npos)
                    fail("safety", "unrepresentable legacy dependency path");
                dirs.insert(dir);
            }
            for (auto &sub : dependencies_of(node))
                self(self, sub);
        };
        walk(walk, id);
        if (dirs.empty())
            continue;
        string contents;
        for (auto &dir : dirs)
            contents += dir + "\n";
        auto file = local(plan.root, ".cx/legacy-" + hash(contents) + ".txt", "safety");
        if (fs::is_symlink(file))
            fail("safety", "unsafe legacy manifest path");
        if (!fs::is_regular_file(file) || read(file) != contents)
            write(file, contents);
        session.roots.emplace(id, file);
    }
}
Json diagnostic(string code, const string &id, string message) {
    return {{"kind", "diagnostic"},
            {"code", std::move(code)},
            {"severity", "error"},
            {"package", id},
            {"message", std::move(message)}};
}
struct Audit {
    const Plan &plan;
    const Options &options;
    const SafetySession &session;
    Json evidence = Json{{"format", "cx-safety-evidence/1"},
                         {"schema", 1},
                         {"diagnostics", Json::array()},
                         {"regions", Json::array()},
                         {"completeMemorySafetyProof", false}};
    std::map<string, Json> regions;
    size_t functions = 0;
    size_t completed = 0;
    size_t proof_units = 0;
    size_t proof_total = 0;
    Json proof_counts = Json{{"bounds", 0}, {"arithmetic", 0}, {"division", 0}, {"shift", 0}};
    Json proof_sites = Json::array();

    void collect_proofs(const SafetySession::Unit &u, const Json &summary) {
        if (!summary.contains("portableChecks"))
            return;
        auto bad = [&]() {
            fail("safety", "invalid portable check record from CXC for " + u8(u.file));
        };
        if (session.settings.at(u.id).value("guarantee", "") != "portable")
            bad();
        const auto &input = summary.at("portableChecks");
        if (!input.is_object() || !input.contains("examples") || !input.at("examples").is_array())
            bad();
        Json seen = Json::object();
        size_t unit_total = 0;
        for (auto &[category, value] : proof_counts.items()) {
            if (!input.contains(category) || !input.at(category).is_number_unsigned())
                bad();
            auto count = input.at(category).get<size_t>();
            if (count > std::numeric_limits<size_t>::max() - proof_total)
                bad();
            value = value.get<size_t>() + count;
            proof_total += count;
            unit_total += count;
            seen[category] = 0;
        }
        if (input.at("examples").size() != std::min(size_t(32), unit_total))
            bad();
        for (auto entry : input.at("examples")) {
            if (!entry.is_object() || !entry.contains("operation") ||
                !entry.at("operation").is_string() || !entry.contains("use"))
                bad();
            const auto &use = entry.at("use");
            auto category = entry.at("operation").get<string>();
            if (!seen.contains(category) || !use.is_object() || !use.contains("file") ||
                !use.at("file").is_string() || !use.contains("line") ||
                !use.at("line").is_number_unsigned() || !use.contains("column") ||
                !use.at("column").is_number_unsigned())
                bad();
            auto count = seen.at(category).get<size_t>() + 1;
            if (count > input.at(category).get<size_t>())
                bad();
            seen[category] = count;
            if (proof_sites.size() < 64) {
                entry["package"] = u.id;
                proof_sites.push_back(std::move(entry));
            }
        }
        ++proof_units;
    }

    Audit(const Plan &p, const Options &o) : plan(p), options(o), session(*o.verifier) {
        evidence["policies"] = session.settings;
        evidence["modes"] = session.modes;
        evidence["target"] = plan.target.id;
        evidence["compiler"] = session.compiler;
        Json packages = Json::object();
        for (const auto &[id, n] : plan.nodes)
            packages[id] =
                hash(Json::array({n.cfg, n.deps, n.dev_deps, n.tools, n.registry}).dump());
        evidence["manifestDigests"] = packages;
        auto digest = [&](const Json &settings, const Json &modes, const Json &inputs) {
            return hash(Json::array({settings, modes, plan.roots, plan.target.id, session.compiler,
                                     inputs, options.release})
                            .dump());
        };
        evidence["policySha256"] = digest(session.settings, session.modes, packages);
        // A full review includes development dependencies. Non-test builds resolve
        // only regular and host dependencies, so also pin that exact subgraph.
        Json settings = Json::object(), modes = Json::object(), inputs = Json::object();
        Strings pending = plan.roots;
        while (!pending.empty()) {
            auto id = pending.back();
            pending.pop_back();
            if (inputs.contains(id))
                continue;
            const auto &n = plan.nodes.at(id);
            modes[id] = session.modes.at(id);
            settings[id] = session.settings.at(id);
            inputs[id] =
                hash(Json::array({n.cfg, n.deps, Json::array(), n.tools, n.registry}).dump());
            pending.insert(pending.end(), n.deps.begin(), n.deps.end());
            pending.insert(pending.end(), n.tools.begin(), n.tools.end());
        }
        evidence["buildPolicySha256"] = digest(settings, modes, inputs);
    }
    void issue(const string &id, string code, string message, const Json &row = nullptr) {
        auto d = diagnostic(code, id, message);
        if (row.is_object() && row.contains("start"))
            d["use"] = row.at("start");
        evidence["diagnostics"].push_back(std::move(d));
    }
    void region(const SafetySession::Unit &u, Json row) {
        auto &start = row.at("start"), &end = row.at("end");
        const auto &package = plan.nodes.at(u.id);
        auto loc = path(start.at("file").get<string>());
        if (!loc.is_absolute())
            loc = u.cwd / loc;
        loc = fs::weakly_canonical(loc);
        if (auto map = lookup_map(session, loc)) {
            if (start.at("file") != end.at("file") || !map_position(session, start, "file") ||
                !map_position(session, end, "file") || file_hash(map->source) != map->source_hash)
                fail("safety", "incomplete or stale unsafe attribution for " + u.id);
            loc = map->source;
            // Generated paths can change on relocation. Keep provenance for
            // consumers, but identify reviewed regions by their source alone.
            row["generatedStart"] = start.at("generatedLocation");
            row["generatedEnd"] = end.at("generatedLocation");
            start.erase("generatedLocation");
            end.erase("generatedLocation");
        }
        auto last = end.at("line").get<size_t>(), first = start.at("line").get<size_t>();
        if (!first || last < first || start.at("file") != end.at("file") ||
            !fs::is_regular_file(loc) || !inside(plan.root, loc))
            fail("safety", "unsafe source attribution failed for " + u.id);
        auto label = u8(loc.lexically_relative(plan.root));
        start["file"] = label;
        end["file"] = label;
        auto source = read(loc);
        std::istringstream stream(source);
        string line, fragment, comment;
        size_t i = 0;
        while (i < last && std::getline(stream, line)) {
            ++i;
            if (i >= first)
                fragment += line + "\n";
            if (i + 1 >= first && i <= last && comment.empty()) {
                auto l = trim(line);
                if (l.starts_with("//")) {
                    l = trim(l.substr(2));
                    if (l.starts_with("SAFETY:"))
                        comment = trim(l.substr(7));
                }
            }
        }
        if (i < last)
            fail("safety", "unsafe source range outside " + label);
        row["package"] = package.id;
        row["comment"] = comment;
        row["fileSha256"] = hash(source);
        row["sha256"] = hash(Json::array({u.id, start, end, row.at("kind"), row.at("category"),
                                          row.at("fileSha256"), fragment})
                                 .dump());
        const auto fingerprint = row.at("sha256").get<string>();
        regions.emplace(fingerprint, std::move(row));
    }

    void consume(const SafetySession::Unit &u, bool success) {
        if (!fs::is_regular_file(u.report)) {
            if (success)
                fail("safety", "CXC produced no semantic evidence for " + u8(u.file));
            return;
        }
        std::istringstream in(read(u.report));
        string line;
        bool started = false, finished = false;
        size_t grants = 0, errors = 0;
        while (std::getline(in, line)) {
            auto row = Json::parse(line);
            auto kind = row.at("kind").get<string>();
            if (finished || (!started && kind != "policy"))
                fail("safety", "unexpected CXC report order");
            if (kind == "policy") {
                const auto &cfg = session.settings.at(u.id);
                int mode = cfg.value("unsafe", "") == "forbid" ? 2 : 1;
                if (started || row.at("version") != 1 || row.at("mode") != mode ||
                    row.at("portable") != (cfg.value("guarantee", "") == "portable"))
                    fail("safety", "CXC did not enforce the required policy");
                started = true;
            } else if (kind == "diagnostic") {
                row["package"] = u.id;
                map_row(session, row);
                ++errors;
                evidence["diagnostics"].push_back(std::move(row));
            } else if (kind == "function" || kind == "block") {
                ++grants;
                region(u, std::move(row));
            } else if (kind == "summary") {
                if (row.at("unsafe") != grants || row.at("errors") != errors)
                    fail("safety", "inconsistent counts in CXC evidence for " + u8(u.file));
                finished = true;
                collect_proofs(u, row);
                functions += row.at("functions").get<size_t>();
                ++completed;
            } else
                fail("safety", "unknown record in CXC verification stream");
        }
        if (success && !finished)
            fail("safety", "the compiler safety report is incomplete");
    }

    void policy(const string &id, const Json &cfg) {
        auto rules = cfg.value("audit", Json::object());
        Path base;
        if (!options.safety_baseline.empty())
            base = fs::absolute(path(options.safety_baseline));
        else if (rules.contains("baseline"))
            base = local(plan.root, rules.at("baseline").get<string>(), "safety.audit.baseline");
        bool deny_new = rules.value("deny_new_unsafe", false) || !options.safety_baseline.empty();
        bool reviewed = rules.value("deny_unreviewed_unsafe", false);
        std::set<string> known, approved;
        if (!base.empty()) {
            if (fs::is_symlink(base) || !fs::is_regular_file(base))
                fail("safety", "missing reviewed baseline " + u8(base));
            auto bytes = read(base);
            if (!options.safety_digest.empty() && hash(bytes) != options.safety_digest)
                fail("safety", "reviewed evidence does not match the trusted baseline SHA-256");
            auto data = Json::parse(bytes);
            if (data.value("format", "") != "cx-safety-evidence/1" ||
                !data.value("complete", false))
                fail("safety", "expected a complete safety report as baseline");
            const bool production = options.command != "test" && options.command != "safety" &&
                                    !options.dev_dependencies;
            const auto actual = evidence.at("policySha256").get<string>();
            if (data.value("policySha256", "") != actual &&
                !(production && data.value("buildPolicySha256", "") == actual))
                issue(id, "CX1109", "compiler safety policy differs from the reviewed baseline");
            for (auto &item : data.at("regions")) {
                if (item.at("package") != id)
                    continue;
                string digest = item.at("sha256");
                known.insert(digest);
                if (item.value("approved", false))
                    approved.insert(digest);
            }
        }
        size_t blocks = 0;
        for (auto &[digest, item] : regions) {
            if (item.at("package") != id)
                continue;
            if (item.at("kind") == "block")
                ++blocks;
            item["approved"] = approved.contains(digest);
            item["baseline"] = known.contains(digest);
            if (rules.value("require_safety_comment", false) && item.at("comment") == "")
                issue(id, "CX1106", "missing SAFETY comment", item);
            if (deny_new && !known.contains(digest))
                issue(id, "CX1107", "unsafe region is new or its file changed", item);
            if (reviewed && !approved.contains(digest))
                issue(id, "CX1108", "unsafe region lacks an independent approval", item);
        }
        if (blocks > rules.value("max_unsafe_blocks", size_t{1000000}))
            issue(id, "CX1105", "unsafe block budget exceeded");
    }

    Json collect(bool success, const string &failure = {}) {
        for (auto &[key, u] : session.units)
            consume(u, success);
        if (success && completed == 0)
            fail("safety", "no C++ translation units supplied safety evidence");
        if (!failure.empty() && evidence.at("diagnostics").empty()) {
            auto messages = compiler_messages(failure);
            if (messages.empty())
                messages.push_back(
                    {{"code", "compiler"}, {"severity", "error"}, {"message", failure}});
            evidence["diagnostics"] = std::move(messages);
        }
        for (auto &[id, cfg] : session.settings.items())
            policy(id, cfg);
        for (auto &[key, row] : regions)
            evidence["regions"].push_back(row);
        auto &diagnostics = evidence["diagnostics"];
        annotate_safety(diagnostics);
        evidence["complete"] = success && completed == session.units.size();
        evidence["functions"] = functions;
        evidence["translationUnits"] = completed;
        if (proof_units) {
            proof_counts["total"] = proof_total;
            proof_counts["translationUnits"] = proof_units;
            proof_counts["omitted"] = proof_total - proof_sites.size();
            proof_counts["examples"] = std::move(proof_sites);
            evidence["portableChecks"] = std::move(proof_counts);
        }
        evidence["unsafeBlocks"] = std::count_if(
            regions.begin(), regions.end(), [](auto &p) { return p.second.at("kind") == "block"; });
        evidence["unsafeFunctions"] = regions.size() - evidence["unsafeBlocks"].get<size_t>();
        evidence["ok"] = success && diagnostics.empty();
        return evidence;
    }
};
void show_audit(const Json &report, const Options &opt) {
    if (opt.json) {
        std::cout << json_text(report);
        return;
    }
    std::cout << report.at("translationUnits").dump() << " translation units, " << report.at("functions").dump()
         << " checked functions, " << report.at("unsafeBlocks").dump() << " unsafe blocks, "
         << report.at("unsafeFunctions").dump() << " unsafe function declarations\n";
    if (report.contains("portableChecks")) {
        const auto &p = report.at("portableChecks");
        std::cout << p.at("total").dump() << " portable checks proven across " << p.at("translationUnits").dump()
             << " translation units, " << p.at("bounds").dump() << " bounds, " << p.at("division").dump()
             << " division, " << p.at("shift").dump() << " shift, " << p.at("arithmetic").dump()
             << " arithmetic\n";
    }
    for (const auto &r : report.at("regions")) {
        const auto &at = r.at("start");
        std::cout << at.at("file").get<string>() << ":" << at.at("line").dump() << ":" << at.at("column").dump()
             << "  " << r.at("category").get<string>() << "  "
             << r.at("sha256").get<string>().substr(0, 16) << "\n";
    }
    for (const auto &d : report.at("diagnostics"))
        std::cerr << d.value("code", "compiler") << "  " << d.value("message", "unknown") << "\n";
}
} // namespace

int run_checked(const Plan &plan, const Compiler &cc, Options &opt) {
    if (!semantic_safety(plan, opt))
        return execute(plan, cc, opt);
    if (cc.family != "cxc")
        fail("safety", "strict mode requires a CXC semantic frontend");
    opt.verifier = configuration(plan, opt);
    auto &s = *opt.verifier;
    s.compiler = cc.data();
    legacy_paths(plan, s);
    auto perform = [&](Options &request) {
        try {
            return execute(plan, cc, request);
        } catch (internal::Failure &failure) {
            map_error(s, failure);
            throw;
        }
    };
    bool inspection = opt.command == "safety";
    bool gated = inspection || !opt.safety_baseline.empty();
    for (const auto &[id, cfg] : s.settings.items())
        if (cfg.contains("audit"))
            gated = true;
    if (gated) {
        Options check = opt;
        check.command = "check";
        check.include_tests = inspection || opt.command == "test";
        check.force = true;
        check.json = false;
        check.target_report = nullptr;
        check.api_check.reset();
        check.arg.clear();
        s.capture = std::make_shared<Temp>();
        Json report;
        try {
            if (perform(check) != 0)
                fail("safety", "safety check failed");
            report = Audit(plan, opt).collect(true);
        } catch (internal::Failure &e) {
            if (e.code != "compiler" && e.code != "precompile" && e.code != "cppfront")
                throw;
            report = Audit(plan, opt).collect(false, e.what());
            if (!inspection) {
                e.evidence = report;
                throw;
            }
        }
        s.capture.reset();
        if (inspection) {
            show_audit(report, opt);
            return report.at("ok").get<bool>() ? 0 : 1;
        }
        if (!report.at("ok").get<bool>()) {
            const auto &first = report.at("diagnostics").at(0);
            internal::Failure error("safety", first.value("code", "compiler") + " " +
                                                  first.value("message", "safety policy rejected"));
            error.evidence = report;
            throw error;
        }
    }
    return perform(opt);
}
} // namespace cx
