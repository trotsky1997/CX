#include "safety.hpp"
#include <iostream>
#include "output.hpp"
#include <algorithm>

namespace cx {
namespace {
struct Rule {
    string name;
    Strings gcc, clang;
    string runtime, scope;
};
const std::vector<Rule> &rules() {
    static const std::vector<Rule> data = {
        {"initialization",
         {"uninitialized", "maybe-uninitialized"},
         {"uninitialized", "sometimes-uninitialized"},
         "",
         "compiler dataflow. Some paths require optimization"},
        {"bounds",
         {"array-bounds", "stringop-overflow"},
         {"array-bounds", "unsafe-buffer-usage"},
         "address+undefined",
         "compiler diagnostics or instrumented memory accesses on executed paths"},
        {"lifetime",
         {"return-local-addr", "dangling-pointer", "use-after-free"},
         {"return-stack-address", "dangling", "dangling-gsl"},
         "address",
         "compiler diagnostics or executed accesses to poisoned memory"},
        {"conversions",
         {"conversion", "sign-conversion"},
         {"conversion", "sign-conversion"},
         "",
         "implicit narrowing and signedness changes"},
        {"races",
         {},
         {"thread-safety"},
         "thread",
         "annotated locking disciplines or runtime observations of instrumented threads"},
        {"undefinedBehavior",
         {"strict-aliasing", "shift-overflow", "div-by-zero"},
         {"shift-overflow", "division-by-zero"},
         "undefined",
         "selected operations with undefined behavior"}};
    return data;
}
string mode(const Node &n, const Rule &r) {
    if (!n.cfg.contains("safety"))
        return "off";
    return n.cfg.at("safety").value(r.name, "off");
}
Strings switches(const Rule &r, bool clang, const string &level) {
    Strings flags;
    if (level == "warn" || level == "deny") {
        for (auto &key : clang ? r.clang : r.gcc) {
            flags.push_back("-W" + key);
            if (level == "deny")
                flags.push_back("-Werror=" + key);
        }
        if (!clang && r.name == "lifetime")
            flags.insert(flags.end(), {"-Wuse-after-free=3", "-Wdangling-pointer=2"});
    }
    return flags;
}
} // namespace
Strings safety_flags(const Node &node, const Compiler &cc) {
    Strings flags;
    for (auto &r : rules()) {
        auto args = switches(r, cc.clang, mode(node, r));
        flags.insert(flags.end(), args.begin(), args.end());
    }
    return flags;
}
Json safety_policy(const Plan &plan, const Compiler &cc, Options &opt) {
    Json rows = Json::array();
    Strings blockers;
    for (auto &[id, node] : plan.nodes) {
        if (!node.cfg.contains("safety") && opt.command != "safety")
            continue;
        for (auto &rule : rules()) {
            auto level = mode(node, rule);
            if (level == "off" && opt.command != "safety")
                continue;
            auto flags = switches(rule, cc.clang, level);
            bool ok = true;
            string evidence = "none", reason;
            if (level == "checked" || level == "enforced") {
                ok = cc.has_safety;
                evidence = level == "checked" ? "CXC bounds validation and runtime traps"
                                              : "CXC lifetime and borrow analysis";
                if (!ok)
                    reason = "a CXC SDK with the semantic frontend is required";
            } else if (level == "proof") {
                ok = false;
                reason = "no sound proof engine for this rule and language mode";
            } else if (level == "runtime") {
#ifdef _WIN32
                if (rule.runtime == "thread" || !cc.clang) {
                    ok = false;
                    reason = rule.runtime == "thread"
                                 ? "ThreadSanitizer is unavailable on this Windows target"
                                 : "Windows runtime checks require Clang";
                } else
#endif
                    if (rule.runtime.empty() || node.is_host) {
                    ok = false;
                    reason =
                        "no verified runtime instrumentation for this rule on this selected target";
                } else {
                    evidence = "runtime instrumentation";
                    if (rule.runtime.contains("address"))
                        opt.asan = true;
                    if (rule.runtime.contains("undefined"))
                        opt.ubsan = true;
                    if (rule.runtime == "thread")
                        opt.tsan = true;
                }
            } else if (level == "warn" || level == "deny") {
                evidence = level == "deny" ? "promoted compiler warning" : "compiler warning";
                if (flags.empty()) {
                    ok = false;
                    reason = "selected frontend lacks a diagnostic for this rule";
                }
            }
            if (!ok)
                blockers.push_back(id + "." + rule.name + " (" + level + ") " + reason);
            rows.push_back({{"package", id},
                            {"rule", rule.name},
                            {"request", level},
                            {"supported", ok},
                            {"diagnostics", flags},
                            {"runtimeOption", rule.runtime},
                            {"evidence", evidence},
                            {"reason", reason},
                            {"scope", rule.scope},
                            {"proof", false}});
        }
    }
    if (opt.asan && opt.tsan)
        blockers.push_back("AddressSanitizer and ThreadSanitizer require separate runs");
    return {
        {"schema", 1},
        {"compiler", cc.data()},
        {"target", plan.target.id},
        {"rules", rows},
        {"blockers", blockers},
        {"instrumentation",
         {{"address", opt.asan}, {"undefined", opt.ubsan}, {"thread", opt.tsan}}},
        {"scope", "requested configuration only. Running instrumented code is a separate step"}};
}
int describe_safety(const Plan &plan, const Options &opt) {
    auto cc = compiler_for(plan, opt);
    auto settings = opt;
    auto evidence = safety_policy(plan, cc, settings);
    auto checks = describe_checks(plan, opt);
    evidence["format"] = "cx-safety-policy/1";
    evidence["modes"] = std::move(checks.at("modes"));
    evidence["semanticChecks"] = checks.at("semanticChecks");
    evidence["completeMemorySafetyProof"] = checks.at("completeMemorySafetyProof");
    evidence["policies"] =
        checks.contains("rules") ? std::move(checks.at("rules")) : Json::object();
    for (auto &issue : plan.issues)
        evidence["blockers"].push_back(issue);
    if (opt.json)
        std::cout << json_text(evidence);
    else {
        for (const auto &[id, policy] : evidence.at("policies").items()) {
            std::cout << id << "  semantic  " << policy.at("mode").get<string>() << "  guarantee="
                 << policy.at("guarantee").get<string>()
                 << " unsafe=" << policy.at("unsafe").get<string>();
            if (policy.contains("max_unsafe_blocks"))
                std::cout << " max_unsafe_blocks=" << policy.at("max_unsafe_blocks").get<size_t>();
            std::cout << "\n";
        }
        for (auto &row : evidence.at("rules"))
            std::cout << row.at("package").get<string>() << "  " << row.at("rule").get<string>() << "  "
                 << row.at("request").get<string>() << "  " << row.at("evidence").get<string>()
                 << "\n";
        for (auto &why : evidence.at("blockers"))
            std::cerr << "cx[safety] " << why.get<string>() << "\n";
    }
    return evidence.at("blockers").empty() ? 0 : 1;
}
} // namespace cx
