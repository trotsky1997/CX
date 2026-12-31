#include "scenario.hpp"
#include <iostream>
#include <cmath>
#include "../support/cx/criteria.hpp"
#include <algorithm>
#include <chrono>
#include <regex>
#include <sstream>

namespace cx {
namespace {
void check_name(const string &s) {
    static const std::regex valid("^[a-zA-Z0-9][a-zA-Z0-9._-]{0,79}$");
    if (!std::regex_match(s, valid))
        fail("scenario", "give the scenario a short name without path components");
}
Json criterion(const string &text) {
    if (text.empty())
        return nullptr;
    auto j = Json::parse(text, nullptr, false);
    if (j.is_discarded())
        fail("scenario", "--expect is a JSON value");
    return j;
}
Path location(const Path &root, const string &label) {
    check_name(label);
    return local(root, ".cx/scenarios/" + label, "scenario");
}
void validate(const Json &record) {
    if (!record.is_object() || record.value("schema", 0) != 1 ||
        record.value("expression", "").empty() ||
        record.at("expression").get<string>().size() > 32768)
        fail("scenario", "unsupported or empty call record");
    check_name(record.at("name"));
    check_name(record.at("package"));
    auto kind = record.value("evaluation", "runtime");
    if (kind != "runtime" && kind != "constexpr" && kind != "both")
        fail("scenario", "unsupported evaluation mode");
    if (record.contains("inputs") &&
        (!record.at("inputs").is_object() || record.at("inputs").size() > 64))
        fail("scenario", "invalid input list");
    if (record.value("tolerance", 0.) < 0 || !std::isfinite(record.value("tolerance", 0.)))
        fail("scenario", "negative tolerance is invalid");
    for (auto &mod : record.at("modules").get<Strings>()) {
        static const std::regex module(R"([A-Za-z_][A-Za-z0-9_]*(\.[A-Za-z_][A-Za-z0-9_]*)*)");
        if (!std::regex_match(mod, module))
            fail("scenario", "invalid module name");
    }
}
string execution_mode(const Options &opt) {
    if (opt.asan)
        return opt.ubsan ? "asan+ubsan" : "asan";
    if (opt.tsan)
        return "tsan";
    if (opt.ubsan)
        return "ubsan";
    return opt.release ? "release" : "dev";
}
} // namespace
static void import_modules(std::ostringstream &text, const Node &node, const Options &o) {
    if (!o.save.empty())
        check_name(o.save);
    criterion(o.expected);
    auto modules = o.modules.empty() ? node.cfg.value("exports", Strings{}) : o.modules;
    if (modules.empty())
        fail("call", "select an exported library with -p or provide --import NAME");
    for (const auto &name : modules) {
        if (!std::regex_match(name,
                              std::regex(R"([A-Za-z_][A-Za-z0-9_]*(\.[A-Za-z_][A-Za-z0-9_]*)*)")))
            fail("call", "invalid module name");
        text << "import " << name << ";\n";
    }
}
string compact_call(const Node &node, const Options &o) {
    // Keep the generated TU small for scalar and RGBA results. Expressions
    // using the trace, JSON or stream environment retain the general renderer.
    if (o.arg.size() > 2048 || o.arg.find_first_of("\r\n#\";") != string::npos ||
        o.arg.contains("[]") || o.arg.contains("std::") || o.arg.contains("nlohmann") ||
        o.arg.contains("cx::"))
        return {};
    std::ostringstream text;
    text << "#include <cstdio>\n#include <type_traits>\n";
    import_modules(text, node, o);
    text << R"cpp(
template<class T> static void cx_scalar(const T& v) {
    using Value=std::remove_cv_t<T>;
    if constexpr (std::is_same_v<Value,bool>) std::fputs(v?"true":"false",stdout);
    else if constexpr (std::is_integral_v<Value> && sizeof(Value)<=sizeof(unsigned long long)) {
        if constexpr (std::is_signed_v<Value>) std::printf("%lld",static_cast<long long>(v));
        else std::printf("%llu",static_cast<unsigned long long>(v));
    } else if constexpr (std::is_floating_point_v<Value>) {
        auto d=static_cast<double>(v);
        if(__builtin_isfinite(d)) std::printf("%.17e",d);
        else std::fputs("null",stdout);
    } else static_assert(sizeof(T)==0,"CX_REQUIRES_GENERAL_SERIALIZER");
}
template<class T> static void cx_value(const T& v) {
    if constexpr (requires{v.r;v.g;v.b;v.a;}) {
        std::putchar('[');
        cx_scalar(v.r); std::putchar(','); cx_scalar(v.g); std::putchar(',');
        cx_scalar(v.b); std::putchar(','); cx_scalar(v.a); std::putchar(']');
    } else cx_scalar(v);
}
template<class T, class U=void> static void cx_observe(const T& actual,const U* constant=nullptr) {
    std::fputs("\nCX_VALUE {\"actual\":",stdout);
    cx_value(actual);
    if constexpr (!std::is_void_v<U>) {
        std::fputs(",\"constant\":",stdout);
        cx_value(*constant);
    }
    std::fputs("}\n",stdout);
}
int main() {
)cpp";
    if (o.evaluation == "constexpr" || o.evaluation == "both")
        text << "    constexpr auto frozen=(\n" << o.arg << "\n    );\n";
    if (o.evaluation == "constexpr")
        text << "    cx_observe(frozen,&frozen);\n";
    else
        text << "    cx_observe((\n"
             << o.arg << "\n    )" << (o.evaluation == "both" ? ",&frozen" : "") << ");\n";
    text << "}\n";
    return text.str();
}
string scenario_entry(const Node &node, const Options &o) {
    std::ostringstream text;
    text << "#include <cx/json_profile.hpp>\n#include <cx/trace.hpp>\n#include <cmath>\n#include "
            "<iostream>\n#include <sstream>\n";
    import_modules(text, node, o);
    text << R"cpp(
template<class T>
static nlohmann::json cx_describe(const T& value) {
    if constexpr(requires{value.r;value.g;value.b;value.a;})
        return nlohmann::json::array({value.r,value.g,value.b,value.a});
    else if constexpr(requires{nlohmann::json(value);}) return nlohmann::json(value);
    else if constexpr(requires(std::ostream& out){out << value;}) {
        std::ostringstream out;
        out << value;
        return out.str();
    } else static_assert(sizeof(T)==0,"provide a JSON or stream conversion for this return type");
}
template<class T>
static nlohmann::json cx_capture(const T& value,nlohmann::json& report,const std::string& phase) {
    if constexpr(requires{value.cx_result;value.cx_steps.steps;value.cx_steps.dropped;}) {
        const auto& log=value.cx_steps;
        nlohmann::json rows=nlohmann::json::array();
        for(std::size_t i=0;i<log.size && i<log.steps.size();++i) {
            const auto& step=log.steps[i];
            nlohmann::json row={{"index",i+1},{"name",std::string(step.name.data(),std::min(step.name.size(),step.length))},
                {"file",step.site.file_name()},{"line",step.site.line()},{"column",step.site.column()},
                {"function",step.site.function_name()},{"constant",step.in_constant_evaluation}};
            switch(step.kind) {
                case cx::step_kind::boolean: row["kind"]="bool";row["value"]=bool(step.unsigned_value);break;
                case cx::step_kind::signed_integer: row["kind"]="signed";row["value"]=step.signed_value;break;
                case cx::step_kind::unsigned_integer: row["kind"]="unsigned";row["value"]=step.unsigned_value;break;
                case cx::step_kind::floating:
                    row["kind"]="float";
                    if(std::isfinite(step.floating_value)) row["value"]=step.floating_value;
                    else row["value"]=std::isnan(step.floating_value)?"nan":std::signbit(step.floating_value)?"-inf":"inf";
                    break;
            }
            rows.push_back(std::move(row));
        }
        report["steps"][phase]={{"origin","instrumented"},{"dropped",log.dropped},{"rows",std::move(rows)}};
        return cx_describe(value.cx_result);
    } else return cx_describe(value);
}
int main() {
    nlohmann::json evidence=nlohmann::json::object();
)cpp";
    if (o.evaluation == "constexpr" || o.evaluation == "both")
        text << "    constexpr auto frozen=(\n"
             << o.arg
             << "\n    );\n    evidence[\"constant\"]=cx_capture(frozen,evidence,\"constexpr\");\n";
    if (o.evaluation != "constexpr")
        text << "    evidence[\"actual\"]=cx_capture((\n"
             << o.arg << "\n    ),evidence,\"runtime\");\n";
    else
        text << "    evidence[\"actual\"]=evidence[\"constant\"];\n";
    text << "    std::cout<<\"\\nCX_VALUE \"<<evidence.dump()<<\"\\n\";\n}\n";
    return text.str();
}
static Json compare_steps(const Json &left, const Json &right) {
    if (!left.is_object() || !right.is_object())
        return {{"status", "unobserved"}};
    auto &a = left.at("rows");
    auto &b = right.at("rows");
    auto count = std::min(a.size(), b.size());
    size_t i = 0;
    for (; i < count; ++i) {
        bool changed = false;
        for (auto k : {"name", "kind", "value"})
            if (a.at(i).at(k) != b.at(i).at(k)) {
                changed = true;
                break;
            }
        if (changed)
            break;
    }
    auto complete = left.value("dropped", 0) == 0 && right.value("dropped", 0) == 0;
    if (i == a.size() && i == b.size())
        return {{"status", complete ? "equal" : "truncated"}, {"matched", i}};
    return {{"status", "diverged"},
            {"index", i + 1},
            {"complete", complete},
            {"before", i < a.size() ? a.at(i) : Json(nullptr)},
            {"after", i < b.size() ? b.at(i) : Json(nullptr)}};
}
int record_call(const Plan &plan, const Compiler &c, const Options &o, const Json &summary,
                const Path &exe) {
    auto &root = plan.nodes.at(plan.roots.front());
    Json spec = {{"schema", 1},
                 {"name", o.save},
                 {"package", root.alias},
                 {"expression", o.arg},
                 {"modules", o.modules.empty() ? root.cfg.at("exports") : Json(o.modules)},
                 {"cpp", root.cfg.at("cpp")},
                 {"target", plan.target.id},
                 {"compiler", c.family}};
    // Remember how the request was locked as well as its resolved values.
    if (o.compiler.empty())
        spec["defaultCompiler"] = true;
    if (!o.cpp)
        spec["defaultCpp"] = true;
    if (!o.input_hashes.empty())
        spec["inputs"] = o.input_hashes;
    if (o.asan)
        spec["asan"] = true;
    if (o.ubsan)
        spec["ubsan"] = true;
    if (o.tsan)
        spec["tsan"] = true;
    if (o.strict)
        spec["strict"] = true;
    if (!o.expected.empty())
        spec["expected"] = criterion(o.expected);
    if (!o.evaluation.empty() && o.evaluation != "runtime")
        spec["evaluation"] = o.evaluation;
    if (o.tolerance > 0)
        spec["tolerance"] = o.tolerance;
    if (!o.features.empty())
        spec["features"] = o.features;
    if (o.release)
        spec["release"] = true;
    if (o.channel_preview)
        spec["preview"] = true;
    if (!o.derive_from.empty()) {
        auto ancestor = Json::parse(read(location(plan.root, o.derive_from) / "scenario.json"));
        spec["lineage"] = {{"previous", o.derive_from},
                           {"previousId", hash(ancestor.dump())},
                           {"reason", o.reason}};
    }
    if (!o.experiment.empty())
        spec["experiment"] = o.experiment;
    Path history;
    if (!o.save.empty()) {
        validate(spec);
        auto folder = location(plan.root, o.save);
        auto descriptor = local(folder, "scenario.json", "scenario");
        if (fs::exists(descriptor)) {
            auto previous = Json::parse(read(descriptor));
            if (previous.contains("lineage") && !spec.contains("lineage"))
                spec["lineage"] = previous.at("lineage");
            if (previous != spec)
                fail(
                    "scenario",
                    "the saved input, toolchain or criterion differs. Choose a new scenario name.");
        } else
            write(descriptor, spec.dump(2) + "\n");
        history = local(folder, "history", "scenario history");
    }
    Json units = Json::array();
    for (auto &u : summary.at("units"))
        units.push_back(u.at("key"));
    Json evidence = {{"schema", 1},
                     {"scenario", spec},
                     {"contractId", hash(spec.dump())},
                     {"program", hash(units.dump())},
                     {"binary", file_hash(exe)},
                     {"compiler", c.data()},
                     {"host", host().id},
                     {"profile", execution_mode(o)},
                     {"sandbox", o.isolated},
                     {"scope", "selected module closure"},
                     {"completeApplicationChecked", false},
                     {"bindingStatus", "not-collected"},
                     {"calls", Json::array()}};
    for (auto &u : summary.at("units"))
        if (u.at("test") == "cx-call")
            evidence["serializer"] = u.value("serializer", "general");
    evidence["sources"] = Json::object();
    for (auto &u : summary.at("units")) {
        auto label = u.at("label").get<string>();
        if (u.at("package") == "@std" || label.starts_with(".cx/") || label.starts_with("../") ||
            path(label).is_absolute())
            continue;
        evidence["sources"][label] = u.at("sourceSha256");
    }
    evidence["dependencies"] = Json::object();
    for (auto &[id, node] : plan.nodes)
        if (node.registry.is_object())
            evidence["dependencies"][id] = node.registry.at("release").at("source").at("sha256");
    evidence["omitted"] = summary.value("omitted", Json::array());
    if (c.clang) {
        auto facts = semantic_facts(plan, c, o, summary);
        for (auto &call : facts.at("calls")) {
            if (call.at("caller") != "main" || !call.at("label").get<string>().contains("/calls/"))
                continue;
            if (call.at("qualified") == "cx_describe" ||
                call.at("name").get<string>().starts_with("operator"))
                continue;
            if (!o.arg.contains(call.at("expression").get<string>()))
                continue;
            evidence["calls"].push_back({{"callee", call.at("qualified")},
                                         {"signature", call.at("signature")},
                                         {"usr", call.at("usr")},
                                         {"expression", call.at("expression")},
                                         {"direct", call.at("direct")}});
        }
        evidence["bindingStatus"] =
            evidence.at("calls").empty() ? "no direct call observed" : "clang";
    }
    auto now = std::chrono::system_clock::now();
    evidence["unixMs"] =
        std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
    auto start = std::chrono::steady_clock::now();
    auto result = run_job(exe, {}, root.dir, o, true);
    evidence["elapsedMs"] =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    scenario_inputs(root.dir, o.input_hashes, {});
    evidence["exitCode"] = result.status;
    if (!result.err.empty())
        evidence["stderr"] = result.err.substr(0, 16384);
    auto pos = result.out.rfind("\nCX_VALUE ");
    bool ok = !result.status && pos != string::npos;
    if (ok) {
        auto observed = Json::parse(result.out.substr(pos + 10), nullptr, false);
        if (!observed.is_object() || !observed.contains("actual"))
            ok = false;
        else {
            auto &actual = observed.at("actual");
            evidence["actual"] = actual;
            if (observed.contains("steps")) {
                const auto &steps = observed.at("steps");
                evidence["steps"] = steps;
                if (o.evaluation == "both")
                    evidence["stepComparison"] =
                        compare_steps(steps.value("constexpr", Json(nullptr)),
                                      steps.value("runtime", Json(nullptr)));
            }
            if (spec.contains("expected") &&
                !value_matches(actual, spec.at("expected"), o.tolerance))
                ok = false;
            if (observed.contains("constant")) {
                evidence["constant"] = observed.at("constant");
                if (o.evaluation == "both") {
                    bool same = value_matches(observed.at("constant"), actual, o.tolerance);
                    evidence["constantMatchesRuntime"] = same;
                    if (!same)
                        ok = false;
                }
                if (spec.contains("expected") &&
                    !value_matches(observed.at("constant"), spec.at("expected"), o.tolerance))
                    ok = false;
            }
        }
    }
    evidence["status"] =
        ok ? ((spec.contains("expected") || o.evaluation == "both") ? "passed" : "observed")
           : "failed";
    if (!history.empty()) {
        string id = std::to_string(evidence.at("unixMs").get<int64_t>()) + "-" + nonce();
        write(history / (id + ".json"), evidence.dump(2) + "\n");
    }
    if (o.json)
        std::cout << evidence.dump(2) << "\n";
    else {
        if (evidence.contains("actual"))
            std::cout << evidence.at("actual").dump() << "\n";
        std::cerr << "    Call  " << evidence.at("status").get<string>() << "  "
             << evidence.at("program").get<string>().substr(0, 12) << "\n";
        if (!ok && spec.contains("expected"))
            std::cerr << "Expected  " << spec.at("expected").dump() << "\n";
        if (!result.err.empty())
            std::cerr << result.err;
    }
    return ok ? 0 : 1;
}
void check_scenario(const Json &record) { validate(record); }
Path scenario_directory(const Path &root, const string &label) {
    auto folder = location(root, label);
    if (folder != root / ".cx/scenarios" / label)
        fail("path", "symbolic link in scenario path");
    return folder;
}
Json scenario_history(const Path &folder, const Json &record) {
    Json log = Json::array();
    auto history = local(folder, "history", "scenario history");
    if (history != folder / "history")
        fail("path", "symlinked scenario history");
    auto id = hash(record.dump());
    if (fs::is_directory(history))
        for (auto &entry : fs::directory_iterator(history))
            if (entry.is_regular_file() && !fs::is_symlink(entry.path()) &&
                entry.path().extension() == ".json") {
                auto obs = Json::parse(read(entry.path()));
                if (obs.at("contractId") != id || obs.at("scenario") != record)
                    fail("scenario", "observation belongs to a different contract");
                log.push_back(std::move(obs));
            }
    std::sort(log.begin(), log.end(),
              [](auto &a, auto &b) { return a.at("unixMs") < b.at("unixMs"); });
    return log;
}
Json call_delta(const Json &a, const Json &b) {
    if (a.at("contractId") != b.at("contractId"))
        fail("scenario", "incomparable scenario versions");
    Json delta = {{"schema", 1},
                  {"contractId", a.at("contractId")},
                  {"before", a.at("program")},
                  {"after", b.at("program")}};
    for (auto field :
         {"actual", "constant", "status", "calls", "compiler", "binary", "profile", "host",
          "sandbox", "sources", "dependencies", "bindingStatus", "elapsedMs"}) {
        auto prior = a.value(field, Json(nullptr)), current = b.value(field, Json(nullptr));
        delta[field] = {{"before", prior}, {"after", current}, {"changed", prior != current}};
    }
    if (a.contains("steps") || b.contains("steps")) {
        for (auto phase : {"constexpr", "runtime"}) {
            auto old = a.value("steps", Json::object()), current = b.value("steps", Json::object());
            if (old.contains(phase) || current.contains(phase))
                delta["stepComparison"][phase] = compare_steps(old.value(phase, Json(nullptr)),
                                                               current.value(phase, Json(nullptr)));
        }
    }

    bool observed =
        a.value("bindingStatus", "") == "clang" && b.value("bindingStatus", "") == "clang";
    delta["bindingVerdict"] =
        observed ? (delta.at("calls").at("changed").get<bool>() ? "changed" : "same")
                 : "unverified";
    delta["semanticScope"] = "direct calls observed in the staged expression";
    delta["costVerdict"] = "single observations only; no performance conclusion";
    return delta;
}
int scenario_command(const Options &o) {
    if (o.workspace)
        fail("scenario", "a saved call belongs to one package");
    auto require = [&](bool condition, const string &message) {
        if (!condition)
            fail("scenario", message);
    };
    require((!o.evidence && o.attach_files.empty()) || o.action == "export",
            "--evidence and --attach require export");
    require(o.attach_files.empty() || o.evidence, "--attach requires --evidence");
    require(o.input_files.empty() || o.action == "pin" || o.action == "derive",
            "add new inputs with pin or derive");
    require(o.trusted_digest.empty() || o.action == "import", "--sha256 requires import");
    require(!o.reproduce || o.action == "verify", "--reproduce requires verify");
    require((o.overlay.empty() && !o.full) || o.action == "preview" || o.action == "verify",
            "--overlay and --full require preview or verify");
    require(o.out.empty() || o.action == "export" || o.action == "preview" || o.action == "verify",
            "--out requires export, preview or verify");
    require(!o.repeat || o.action == "steps" || o.evidence,
            "--at requires steps or export --evidence");
    if (o.watch) {
        if (o.action != "replay")
            fail("scenario", "only replay accepts --watch");
        return monitor(o);
    }
    Project project(fs::current_path(), true);
    auto scope = local(project.root, ".cx/scenarios", "scenarios");
    if (o.action == "list") {
        Strings names;
        if (fs::is_directory(scope))
            for (auto &dir : fs::directory_iterator(scope))
                if (!fs::is_symlink(dir.path()) &&
                    fs::is_regular_file(dir.path() / "scenario.json"))
                    names.push_back(u8(dir.path().filename()));
        std::sort(names.begin(), names.end());
        if (o.json)
            std::cout << Json(names).dump(2) << "\n";
        else
            for (auto &name : names)
                std::cout << name << "\n";
        return 0;
    }
    if (o.action == "import")
        return import_call(o, project.root);
    if (o.action == "preview" || o.action == "verify")
        return preview_command(o, project.root);
    auto folder = location(project.root, o.label);
    auto file = local(folder, "scenario.json", "scenario");
    Options next = o;
    next.command = "call";
    next.save = o.label;
    if (o.action == "derive") {
        if (o.derive_from.empty() || trim(o.reason).empty())
            fail("scenario", "derive needs --from NAME and --reason TEXT");
        if (fs::exists(file))
            fail("scenario", "use a new name for the revised scenario");
        auto ancestor = Json::parse(read(location(project.root, o.derive_from) / "scenario.json"));
        validate(ancestor);
        if (!o.tolerance_explicit)
            next.tolerance = ancestor.value("tolerance", 0.);
        if (next.input_files.empty())
            next.input_hashes = ancestor.value("inputs", Json::object());
        next.strict |= ancestor.value("strict", false);
        next.asan |= ancestor.value("asan", false);
        next.ubsan |= ancestor.value("ubsan", false);
        next.tsan |= ancestor.value("tsan", false);
        if (next.tsan && next.asan)
            fail("scenario", "cannot combine ASan and TSan");
        if (next.arg.empty())
            next.arg = ancestor.at("expression");
        if (next.selector.empty())
            next.selector = ancestor.at("package");
        if (next.compiler.empty() && !ancestor.value("defaultCompiler", false))
            next.compiler = ancestor.at("compiler");
        if (next.modules.empty())
            next.modules = ancestor.at("modules").get<Strings>();
        if (next.expected.empty() && ancestor.contains("expected"))
            next.expected = ancestor.at("expected").dump();
        if (next.evaluation.empty())
            next.evaluation = ancestor.value("evaluation", "runtime");
        if (next.features.empty())
            next.features = ancestor.value("features", Strings{});
        if (!next.cpp && !ancestor.value("defaultCpp", false))
            next.cpp = ancestor.at("cpp");
        if (next.experiment.empty())
            next.experiment = ancestor.value("experiment", "");
        if (next.target.empty())
            next.target = ancestor.at("target");
        next.release = next.release || ancestor.value("release", false);
        next.channel_preview = next.channel_preview || ancestor.value("preview", false);
        return dispatch(next);
    }
    if (o.action == "pin") {
        if (o.arg.empty())
            fail("scenario", "provide a C++ expression");
        if (fs::exists(file))
            fail("scenario", "already pinned. Use replay or choose another name.");
        return dispatch(next);
    }
    if (!fs::is_regular_file(file))
        fail("scenario", "no scenario named " + o.label);
    auto record = Json::parse(read(file));
    validate(record);
    if (record.at("name") != o.label)
        fail("scenario", "scenario name does not match its location");
    if (o.action == "show") {
        std::cout << record.dump(2) << "\n";
        return 0;
    }
    if (o.action == "forget") {
        auto cache = local(project.root, ".cx", "cache");
        Lock lock(cache / "build.lock");
        if (fs::is_symlink(folder / "history") ||
            folder != project.root / ".cx/scenarios" / o.label)
            fail("path", "unsafe scenario history");
        auto history = folder / "history";
        size_t removed = 0;
        if (fs::is_directory(history)) {
            for (auto &e : fs::directory_iterator(history)) {
                if (!e.is_regular_file() || fs::is_symlink(e.path()) ||
                    e.path().extension() != ".json")
                    fail("scenario", "unexpected file in scenario history");
                auto receipt = Json::parse(read(e.path()));
                if (receipt.at("scenario").at("name") != o.label)
                    fail("scenario", "foreign record in history");
            }
            for (auto &e : fs::directory_iterator(history))
                if (fs::remove(e.path()))
                    ++removed;
            fs::remove(history);
        }
        if (!o.history_only) {
            auto ref = folder / "reference.json";
            if (fs::exists(ref)) {
                if (fs::is_symlink(ref) || !fs::is_regular_file(ref) ||
                    Json::parse(read(ref)).at("contractId") != hash(record.dump()))
                    fail("scenario", "foreign reference in scenario folder");
                fs::remove(ref);
            }
            fs::remove(file);
            if (fs::is_empty(folder))
                fs::remove(folder);
        }
        if (o.json)
            std::cout << Json{{"schema", 1},
                         {"name", o.label},
                         {"observationsRemoved", removed},
                         {"historyOnly", o.history_only}}
                        .dump(2)
                 << "\n";
        else
            std::cout << "Forgot " << removed << " observations"
                 << (o.history_only ? "" : " and the scenario")
                 << ". Build and export files are separate.\n";
        return 0;
    }
    if (o.action == "history" || o.action == "compare" || o.action == "steps") {
        Json log = scenario_history(folder, record);
        if (o.action == "steps") {
            if (log.empty() || !log.back().contains("steps"))
                fail("scenario", "no instrumented observations. Return cx::trace<>::finish(value) "
                                 "from the expression.");
            Json result = {{"schema", 1},
                           {"contractId", log.back().at("contractId")},
                           {"program", log.back().at("program")},
                           {"steps", Json::object()}};
            for (auto &[phase, recorded] : log.back().at("steps").items()) {
                if (!o.evaluation.empty() && o.evaluation != "both" && phase != o.evaluation)
                    continue;
                Json selected = recorded;
                if (o.repeat > 0) {
                    auto i = static_cast<size_t>(o.repeat - 1);
                    if (i >= selected.at("rows").size())
                        continue;
                    selected["rows"] = Json::array({recorded.at("rows").at(i)});
                }
                result["steps"][phase] = selected;
            }
            if (result.at("steps").empty())
                fail("scenario", "no such recorded phase or step");
            if (log.back().contains("stepComparison"))
                result["comparison"] = log.back().at("stepComparison");
            if (o.json)
                std::cout << result.dump(2) << "\n";
            else {
                for (auto &[phase, recorded] : result.at("steps").items()) {
                    for (auto &step : recorded.at("rows"))
                        std::cout << phase << " " << step.at("index").dump() << "  "
                             << step.at("name").get<string>() << " = " << step.at("value").dump() << "  "
                             << step.at("file").get<string>() << ":" << step.at("line").dump() << "\n";
                    if (recorded.value("dropped", 0) > 0)
                        std::cerr << recorded.at("dropped").dump() << " observations were dropped\n";
                }
                if (result.contains("comparison"))
                    std::cout << "Comparison  " << result.at("comparison").at("status").get<string>()
                         << "\n";
            }
            return 0;
        }
        if (o.action == "compare") {
            if (log.size() < 2)
                fail("scenario", "comparison needs at least two executions");
            auto &a = log.at(log.size() - 2);
            auto &b = log.back();
            auto delta = call_delta(a, b);
            std::cout << delta.dump(2) << "\n";
            return b.at("status") == "failed" ? 1 : 0;
        }
        std::cout << log.dump(2) << "\n";
        return 0;
    }
    if (o.action == "export")
        return export_call(o, folder, record, project.dirs.at(record.at("package").get<string>()));
    if (o.action != "replay")
        fail("scenario", "unknown scenario action");
    if (!o.expected.empty() || !o.arg.empty() || !o.modules.empty())
        fail("scenario", "a replay cannot change its fixed inputs");
    next.arg = record.at("expression");
    next.modules = record.at("modules").get<Strings>();
    next.selector = record.at("package");
    next.compiler = record.at("compiler");
    next.target = record.at("target");
    next.cpp = record.at("cpp");
    next.experiment = record.value("experiment", "");
    next.evaluation = record.value("evaluation", "runtime");
    next.tolerance = record.value("tolerance", 0.);
    next.input_hashes = record.value("inputs", Json::object());
    for (auto [key, value] :
         std::initializer_list<std::pair<const char *, bool *>>{{"asan", &next.asan},
                                                                {"ubsan", &next.ubsan},
                                                                {"tsan", &next.tsan},
                                                                {"strict", &next.strict}}) {
        bool fixed = record.value(key, false);
        if (*value && !fixed)
            fail("scenario", string("instrumentation differs from the saved contract: ") + key);
        *value = fixed;
    }
    next.features = record.value("features", Strings{});
    next.channel_preview = record.value("preview", false);
    next.release = record.value("release", false);
    if ((!o.evaluation.empty() && o.evaluation != next.evaluation) ||
        (o.tolerance_explicit && o.tolerance != next.tolerance) ||
        (!o.experiment.empty() && o.experiment != next.experiment) ||
        (!o.features.empty() && o.features != next.features) || (o.release && !next.release) ||
        (o.channel_preview && !next.channel_preview))
        fail("scenario",
             "selector conflicts with the saved profile, features, evaluation or tolerance");
    if ((!o.compiler.empty() && o.compiler != next.compiler) ||
        (!o.selector.empty() && o.selector != next.selector) || (o.cpp && o.cpp != next.cpp) ||
        (!o.target.empty() && o.target != next.target))
        fail("scenario", "replay options conflict with the recorded configuration");
    next.replay_spec = record;
    if (record.value("defaultCompiler", false))
        next.compiler.clear();
    if (record.value("defaultCpp", false))
        next.cpp = 0;
    if (record.contains("expected"))
        next.expected = record.at("expected").dump();
    return dispatch(next);
}
} // namespace cx
