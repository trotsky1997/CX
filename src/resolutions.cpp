// SPDX-License-Identifier: Apache-2.0
#include "resolutions.hpp"
#include <iostream>
#include "evidence_scope.hpp"
#include <algorithm>
#include <fstream>

namespace cx {
namespace {
constexpr auto stream_id = "cxc.overload.v1";
constexpr auto result_id = "cx-overload-decisions/1";

string evidence_key(const string &action, const Path &file) {
    return "resolutions/" + hash(Json::array({stream_id, action, u8(file)}).dump());
}

bool valid_event(const Json &event, size_t ordinal) {
    if (!event.is_object() || event.value("schema", "") != stream_id ||
        event.value("event", size_t{}) != ordinal || !event.contains("location") ||
        !event.at("location").is_object())
        return false;
    const auto &site = event.at("location");
    if (site.value("file", "").empty() || site.value("line", 0) < 1 ||
        site.value("columnUnit", "") != "byte")
        return false;
    if (event.value("kind", "") == "lookup")
        return !event.value("name", "").empty() && event.at("ordinary").is_array() &&
               event.at("combined").is_array() && event.at("searched").is_array();
    if (event.value("kind", "") != "resolution")
        return false;
    auto outcome = event.value("outcome", "");
    const auto &entries = event.at("candidates");
    if (!entries.is_array() || entries.empty() ||
        (outcome != "selected" && outcome != "ambiguous" && outcome != "no-viable-candidate"))
        return false;
    size_t selected = 0;
    for (const auto &entry : entries) {
        if (!entry.at("selected").is_boolean() || !entry.at("viability").is_string())
            return false;
        if (entry.at("selected").get<bool>())
            ++selected;
    }
    return selected == (outcome == "selected" ? 1u : 0u);
}

Json read_events(const Path &file) {
    // An explicit trailer distinguishes a genuine empty result from an
    // unsupported switch or a prematurely terminated compiler.
    std::ifstream input(file, std::ios::binary);
    Json events = Json::array();
    string line;
    bool complete = false;
    try {
        while (std::getline(input, line)) {
            Json item = Json::parse(line);
            if (complete)
                fail("resolutions", "unexpected records after the CXC report trailer");
            if (item.at("kind") == "end") {
                if (item.at("schema") != stream_id || item.at("events") != events.size())
                    fail("resolutions", "CXC reported an inconsistent overload event count");
                complete = true;
            } else {
                if (!valid_event(item, events.size() + 1))
                    fail("resolutions", "inconsistent CXC overload event");
                events.push_back(std::move(item));
            }
        }
    } catch (const Json::exception &) {
        fail("resolutions", "unrecognized CXC overload event");
    }
    if (!complete || !input.eof() || input.bad())
        fail("resolutions", "CXC did not finish the requested overload report");
    return events;
}

Json from_cache(const Path &root, const string &action, const Path &source) {
    const auto key = evidence_key(action, source);
    auto stored = load_snapshot(root, key);
    if (!stored.is_object() || !stored.contains("events") || !stored.at("events").is_array() ||
        !stored.contains("checksum") ||
        stored.at("checksum") != hash(key + stored.at("events").dump()))
        return nullptr;
    return std::move(stored.at("events"));
}

bool match(const Json &event, const string &name) {
    if (event.value("name", "") == name)
        return true;
    for (const auto *field : {"candidates", "combined"})
        if (event.contains(field))
            for (const auto &fn : event.at(field))
                if (fn.value("name", "") == name || fn.value("signature", "") == name)
                    return true;
    return false;
}

Json request_evidence(const Json &event, const Json &location, const Json &files) {
    if (!location.is_object() || !location.contains("file") ||
        !location.at("file").is_string() || location.at("file").get_ref<const string &>().empty() ||
        !location.contains("line") || !location.at("line").is_number_integer() ||
        location.at("line") < 1 || !location.contains("column") ||
        !location.at("column").is_number_integer() || location.at("column") < 1 ||
        location.value("columnUnit", "") != "byte" || !files.is_object())
        return nullptr;
    const auto &file = location.at("file").get_ref<const string &>();
    auto input = files.find(file);
    // The frontend commonly reports a main-file path relative to its compile
    // directory. Match it to this unit's explicit label, not an arbitrary file
    // with the same basename. Header requests without recorded bytes stay unknown.
    if (input == files.end() && event.contains("source") && event.at("source").is_string() &&
        event.value("label", "") == file)
        input = files.find(event.at("source").get_ref<const string &>());
    if (input == files.end() || !input.value().is_string())
        return nullptr;
    const auto &sha = input.value().get_ref<const string &>();
    if (sha.size() != 64 || sha.find_first_not_of("0123456789abcdef") != string::npos)
        return nullptr;
    return {{"location", location}, {"sourceSha256", sha}};
}

Json instance_identity(const Json &event, const Json &files) {
    Json context = {{"frames", Json::array()}};
    if (event.contains("inFunction"))
        context["function"] = event.at("inFunction");
    bool sufficient = event.contains("instantiations") &&
                      event.at("instantiations").is_array();
    bool templated = sufficient && !event.at("instantiations").empty();
    bool requests = false;
    if (sufficient)
        for (const auto &frame : event.at("instantiations")) {
            Json identity = Json::object();
            bool binding = false;
            if (!frame.is_object()) {
                sufficient = false;
                context["frames"].push_back(nullptr);
                continue;
            }
            // Declaration locations and parameter/source variable names are
            // observations, not specialization identity. Prefer the semantic
            // spelling already provided by CXC, including explicit arguments.
            for (auto key : {"name", "signature", "owner", "type"})
                if (frame.contains(key)) {
                    if (!frame.at(key).is_string() || frame.at(key).get_ref<const string &>().empty())
                        sufficient = false;
                    else
                        identity[key] = frame.at(key);
                }
            if (frame.contains("substitution")) {
                if (!frame.at("substitution").is_boolean())
                    sufficient = false;
                else
                    identity["substitution"] = frame.at("substitution");
            }
            if (frame.contains("type") && frame.at("type").is_string() &&
                !frame.at("type").get_ref<const string &>().empty())
                binding = true;
            if (identity.contains("signature") &&
                identity.at("signature").get_ref<const string &>().contains('<'))
                binding = true;
            if (frame.contains("templateTypes")) {
                const auto &types = frame.at("templateTypes");
                auto values = Json::array();
                if (!types.is_array() || types.empty())
                    sufficient = false;
                else
                    for (const auto &type : types) {
                        if (!type.is_object() || !type.contains("index") ||
                            (!type.at("index").is_number_unsigned() &&
                             !type.at("index").is_number_integer()) ||
                            type.at("index") < 0 || !type.contains("type") ||
                            !type.at("type").is_string() ||
                            type.at("type").get_ref<const string &>().empty()) {
                            sufficient = false;
                            continue;
                        }
                        values.push_back({{"index", type.at("index")}, {"type", type.at("type")}});
                    }
                if (!values.empty()) {
                    identity["templateTypes"] = std::move(values);
                    binding = true;
                }
            }
            // Static member initializers can have only a name and a request
            // location in v1. Correlate that observed request only while its
            // recorded source bytes remain identical. This is not a recovered
            // complete template argument tuple or a declaration identity.
            if (!binding && frame.contains("location")) {
                auto request = request_evidence(event, frame.at("location"), files);
                if (request.is_object()) {
                    identity["request"] = std::move(request);
                    requests = true;
                    binding = true;
                }
            }
            sufficient = sufficient && binding;
            context["frames"].push_back(std::move(identity));
        }
    Json site = {{"context", context}};
    for (auto key : {"group", "label", "package", "kind", "location"})
        if (event.contains(key))
            site[key] = event.at(key);
    return {{"id", hash(site.dump())},
            {"basis", !sufficient ? "insufficient-context"
                      : requests  ? "instantiation-request"
                      : templated ? "compiler-reported-context"
                                  : "source-site"},
            {"context", std::move(context)}};
}

// Report the exact question answered by the signatures. Moving a declaration,
// changing a losing candidate or changing a function body need not change the
// selected signature. Never infer behavioral or ABI equivalence from a match.
Json selection_delta(const Json &before, const Json &after) {
    auto signatures = [](const Json &batch) {
        Strings names;
        for (const auto &event : batch)
            for (const auto &candidate : event.at("candidates"))
                if (candidate.at("selected").get<bool>()) {
                    auto name = candidate.value("signature", "");
                    if (!name.empty())
                        names.push_back(std::move(name));
                }
        std::ranges::sort(names);
        return names;
    };
    auto a = signatures(before), b = signatures(after);
    string status;
    if (before.empty() || before.size() != after.size())
        status = "unpaired";
    else if (a.size() != before.size() || b.size() != after.size())
        status = "unknown";
    else
        status = a == b ? "same-signatures" : "changed-signatures";
    return {{"status", status}, {"before", std::move(a)}, {"after", std::move(b)}};
}

Json instance_changes(const Strings &before, const Strings &after, const Json &site) {
    struct Batch {
        Json identity;
        Strings before, after;
    };
    std::map<string, Batch> instances;
    auto index = [&](const Strings &entries, bool old) {
        for (const auto &text : entries) {
            auto entry = Json::parse(text);
            auto identity = std::move(entry["instance"]);
            auto &batch = instances[identity.at("id").get<string>()];
            batch.identity = std::move(identity);
            (old ? batch.before : batch.after).push_back(entry.at("evidence").dump());
        }
    };
    index(before, true);
    index(after, false);
    Json result = Json::array();
    for (auto &[_, batch] : instances) {
        std::ranges::sort(batch.before);
        std::ranges::sort(batch.after);
        auto unpack = [](const Strings &rows) {
            auto result = Json::array();
            for (const auto &row : rows)
                result.push_back(Json::parse(row));
            return result;
        };
        string pairing = batch.identity.at("basis") == "insufficient-context" ? "unknown"
                         : batch.before.empty() || batch.after.empty()         ? "unpaired"
                         : batch.before.size() != 1 || batch.after.size() != 1  ? "ambiguous"
                                                                              : "paired";
        Json item = {{"instance", std::move(batch.identity)},
                     {"pairing", pairing},
                     {"change", batch.before.empty()          ? "added"
                                : batch.after.empty()         ? "removed"
                                : batch.before == batch.after ? "unchanged"
                                                               : "changed"},
                     {"before", unpack(batch.before)},
                     {"after", unpack(batch.after)}};
        if (site.at("kind") == "resolution") {
            auto selection = selection_delta(item.at("before"), item.at("after"));
            if (pairing == "ambiguous" || pairing == "unknown")
                selection["status"] = "unknown";
            else if (pairing == "unpaired")
                selection["status"] = "unpaired";
            item["selection"] = std::move(selection);
        }
        result.push_back(std::move(item));
    }
    return result;
}

// Compare a multiset per source position, not the stream ordinal. A macro,
// an implicit constructor and different instantiations may share a position.
Json compare(const Json &baseline, const Json &next, const string &name) {
    for (auto field : {"format", "compiler", "target", "roots", "profile"})
        if (baseline.at(field) != next.at(field))
            fail("resolutions", string(field) + " changed. Save a comparable baseline first.");
    using Batch = std::map<string, Strings>;
    auto index = [&](const Json &report) {
        Batch batches;
        for (const auto &row : report.at("events")) {
            if (!match(row, name))
                continue;
            Json site;
            for (auto key : {"group", "label", "package", "kind", "location", "inFunction"})
                if (row.contains(key))
                    site[key] = row.at(key);
            Json entry;
            for (auto key : {"name", "ordinary", "combined", "searched", "callKind", "outcome",
                             "candidates", "instantiations"})
                if (row.contains(key))
                    entry[key] = row.at(key);
            batches[site.dump()].push_back(
                Json{{"evidence", std::move(entry)},
                     {"instance", instance_identity(row, report.value("files", Json::object()))}}
                    .dump());
        }
        for (auto &[_, entries] : batches)
            std::ranges::sort(entries);
        return batches;
    };
    auto a = index(baseline), b = index(next);
    std::set<string> all;
    for (auto *batch : {&a, &b})
        for (const auto &[site, _] : *batch)
            all.insert(site);
    auto unpack = [](const Strings &entries) {
        Strings evidence;
        for (const auto &entry : entries)
            evidence.push_back(Json::parse(entry).at("evidence").dump());
        std::ranges::sort(evidence);
        Json items = Json::array();
        for (const auto &entry : evidence)
            items.push_back(Json::parse(entry));
        return items;
    };
    Json changes = Json::array(), comparisons = Json::array();
    for (const auto &site : all) {
        auto location = Json::parse(site);
        auto instances = instance_changes(a[site], b[site], location);
        comparisons.push_back({{"site", location}, {"instances", instances}});
        auto before = unpack(a[site]), after = unpack(b[site]);
        if (before == after)
            continue;
        Json diff = {{"site", std::move(location)},
                     {"change", a[site].empty()   ? "added"
                                : b[site].empty() ? "removed"
                                                  : "changed"},
                     {"before", std::move(before)},
                     {"after", std::move(after)}};
        if (diff.at("site").at("kind") == "resolution")
            diff["selection"] = selection_delta(diff.at("before"), diff.at("after"));
        diff["instances"] = std::move(instances);
        changes.push_back(std::move(diff));
    }
    return {{"changes", std::move(changes)}, {"instanceComparisons", std::move(comparisons)}};
}

void print_decisions(const Json &result) {
    for (const auto &row : result.at("rows")) {
        const auto &loc = row.at("location");
        std::cout << loc.at("file").get<string>() << ":" << loc.at("line").dump() << ":" << loc.at("column").dump()
             << "  ";
        if (row.at("kind") == "lookup") {
            std::cout << "lookup " << row.at("name").get<string>() << "  " << row.at("ordinary").size()
                 << " ordinary, " << row.at("combined").size() << " after ADL\n";
            for (const auto &scope : row.at("searched"))
                std::cout << "    searched " << scope.value("kind", "scope") << " "
                     << scope.value("name", "<anonymous>") << "\n";
            continue;
        }
        std::cout << row.at("outcome").get<string>() << "\n";
        if (row.contains("instance") &&
            (row.at("instance").at("basis") != "source-site" ||
             row.at("instance").at("status") != "identified"))
            std::cout << "    instance " << row.at("instance").at("id").get<string>().substr(0, 12)
                 << "  " << row.at("instance").at("basis").get<string>() << "  "
                 << row.at("instance").at("status").get<string>() << "\n";
        for (const auto &fn : row.at("candidates")) {
            std::cout << (fn.at("selected").get<bool>() ? "  -> " : "     ")
                 << fn.value("signature", fn.value("name", "<unnamed>"));
            if (fn.value("deleted", false))
                std::cout << "  [deleted]";
            if (fn.contains("reason"))
                std::cout << "  [" << fn.at("reason").get<string>() << "]";
            if (fn.contains("conversions"))
                for (const auto &conv : fn.at("conversions"))
                    std::cout << "  " << conv.at("rank").get<string>();
            if (fn.contains("declaration") && fn.at("declaration").is_object()) {
                const auto &p = fn.at("declaration");
                std::cout << "  (" << p.at("file").get<string>() << ":" << p.at("line").dump() << ")";
            }
            std::cout << "\n";
        }
    }
    if (result.at("rows").empty())
        std::cout << "No observed lookup or overload decision for " << result.at("name").get<string>()
             << "\n";
    if (!result.at("excluded").empty())
        std::cout << "Excluded " << result.at("excluded").size()
             << " translation units. See --json for scope.\n";
    if (result.contains("changes")) {
        const auto &changes = result.at("changes");
        std::cout << changes.size() << " changed lookup or ranking sites\n";
        for (const auto &row : changes) {
            const auto &where = row.at("site").at("location");
            std::cout << "  " << row.at("change").get<string>() << " "
                 << row.at("site").at("kind").get<string>() << " " << where.at("file").get<string>()
                 << ":" << where.at("line").dump() << ":" << where.at("column").dump() << "\n";
            if (!row.contains("selection"))
                continue;
            const auto &selection = row.at("selection");
            string status = selection.at("status");
            if (status == "same-signatures")
                std::cout << "    aggregate selected signatures unchanged\n";
            else if (status == "changed-signatures")
                std::cout << "    aggregate selected signatures changed\n";
            else
                std::cout << "    comparison " << status << "\n";
            for (const auto *side : {"before", "after"}) {
                if (status == "same-signatures" && std::string_view(side) == "before")
                    continue;
                for (const auto &fn : selection.at(side))
                    std::cout << "    " << side << "  " << fn.get<string>() << "\n";
            }
            for (const auto &instance : row.value("instances", Json::array())) {
                const auto &context = instance.at("instance");
                const auto &choice = instance.at("selection");
                std::cout << "    instance " << context.at("id").get<string>().substr(0, 12) << "  "
                     << instance.at("pairing").get<string>() << "  "
                     << choice.at("status").get<string>() << "\n";
                if (choice.at("status") == "same-signatures")
                    continue;
                for (const auto *side : {"before", "after"})
                    for (const auto &fn : choice.at(side))
                        std::cout << "      " << side << "  " << fn.get<string>() << "\n";
            }
        }
    }
}
} // namespace

void require_resolutions(const Compiler &cc) {
    if (cc.family != "cxc")
        fail("resolutions", "query resolutions needs CXC. Select --compiler cxc.");
    const auto info = Json::parse(invoke(cc.exe, {"--version", "--json"}, fs::current_path(),
                                         "identify CXC overload support"));
    if (!info.contains("overloadReport") || info.at("overloadReport") != stream_id)
        fail("resolutions", "This CXC does not report overload decisions. Install a CXC that "
                            "exposes cxc.overload.v1.");
}

bool ResolutionCapture::reusable(const Path &root, const string &key, const Path &source) const {
    return !enabled || (!key.empty() && from_cache(root, key, source).is_array());
}

void ResolutionCapture::instrument(Strings &command) {
    if (!enabled)
        return;
    reports = std::make_unique<Temp>();
    command.insert(command.begin(), "-fcx-overload-report=" + u8(reports->dir / "decisions.jsonl"));
}

void ResolutionCapture::finish(const Path &root, const string &key, const Path &source) const {
    if (!reports)
        return;
    auto events = read_events(reports->dir / "decisions.jsonl");
    const auto slot = evidence_key(key, source);
    auto checksum = hash(slot + events.dump());
    save_snapshot(root, slot, {{"checksum", checksum}, {"events", std::move(events)}});
}

Json resolution_rows(const Json &report, const string &name, size_t limit) {
    if (name.empty())
        fail("params", "expected a function name or a full CXC signature");
    if (report.value("format", "") != result_id)
        fail("resolutions", "unsupported CXC evidence version");
    Json rows = Json::array();
    std::map<string, size_t> observations;
    // Count the full selection before applying a display limit. A one-row
    // service response must not turn a colliding context into a unique one.
    for (const auto &event : report.at("events"))
        if (match(event, name)) {
            auto instance = instance_identity(event, report.value("files", Json::object()));
            ++observations[instance.at("id").get<string>()];
        }
    for (const auto &event : report.at("events"))
        if (match(event, name)) {
            auto row = event;
            row["instance"] = instance_identity(event, report.value("files", Json::object()));
            auto &instance = row["instance"];
            auto count = observations.at(instance.at("id").get<string>());
            instance["observations"] = count;
            instance["status"] = instance.at("basis") == "insufficient-context" ? "unknown"
                                 : count != 1                                    ? "ambiguous"
                                                                                 : "identified";
            rows.push_back(std::move(row));
            if (limit && rows.size() >= limit)
                break;
        }
    return rows;
}

int query_resolutions(const Plan &plan, const Compiler &cc, const Options &o, const Json &summary) {
    Json report = {{"format", result_id},
                   {"compiler", cc.data()},
                   {"target", plan.target.id},
                   {"profile", o.release ? "release" : "dev"},
                   {"roots", plan.roots},
                   {"events", Json::array()},
                   {"files", Json::object()},
                   {"excluded", Json::array()},
                   {"scope",
                    "Observed CXC named calls and ADL searches outside system headers. "
                    "Candidate lists reflect the work performed, including shortcut decisions. "
                    "Lookup and resolution are separate events. Instance comparisons correlate "
                    "unique reported contexts or instantiation request sites whose recorded "
                    "source bytes still match; they do not recover complete template arguments. "
                    "Collisions and missing context remain unknown."}};
    size_t units = 0, reused = 0;
    for (const auto &unit : summary.at("units")) {
        const string id = unit.at("package");
        if (id == "@std" || unit.value("executionRole", "") == "host" ||
            unit.value("test", "") != "" || unit.value("language", "c++") != "c++") {
            report["excluded"].push_back(
                {{"label", unit.at("label")},
                 {"reason", id == "@std"                                ? "standard-library"
                            : unit.value("executionRole", "") == "host" ? "host"
                            : unit.value("test", "") != ""              ? "test"
                                                           : unit.value("language", "unknown")}});
            continue;
        }
        string source = unit.at("source");
        auto generated = path(unit.value("generatedSource", source));
        auto events = from_cache(plan.root, unit.at("key"), generated);
        if (!events.is_array())
            fail("resolutions",
                 "missing or damaged overload evidence for " + unit.value("label", source));
        ++units;
        reused += unit.value("cached", false);
        report["files"][source] = unit.at("sourceSha256");
        for (auto &event : events) {
            for (auto field :
                 {"group", "label", "package", "module", "source", "imports", "generatedSource"})
                if (unit.contains(field))
                    event[field] = unit.at(field);
            report["events"].push_back(std::move(event));
        }
    }
    for (const auto &[file, digest] : report.at("files").items())
        if (file_hash(path(file)) != digest.get<string>())
            fail("stale", "source changed during overload analysis: " + file);
    report["index"] = {{"analyzed", units - reused}, {"reused", reused}};
    Json result = {{"format", result_id},
                   {"kind", "resolutions"},
                   {"name", o.arg},
                   {"rows", resolution_rows(report, o.arg, 0)}};
    for (auto key : {"compiler", "target", "profile", "roots", "index", "scope", "excluded"})
        result[key] = report.at(key);
    if (!o.baseline.empty()) {
        auto before = load_snapshot(plan.root, "resolution-baseline/" + o.baseline);
        if (!before.is_object())
            fail("resolutions", "No baseline named " + o.baseline + ". Use cx query resolutions " +
                                    o.arg + " --save " + o.baseline + " first.");
        auto comparison = compare(before, report, o.arg);
        result["changes"] = std::move(comparison["changes"]);
        result["instanceComparisons"] = std::move(comparison["instanceComparisons"]);
        result["since"] = o.baseline;
    }
    derived_evidence(plan.root, "latest/resolutions", report, summary.value("sourceInputId", ""));
    if (!o.save.empty()) {
        save_snapshot(plan.root, "resolution-baseline/" + o.save, report);
        result["saved"] = o.save;
    }
    if (o.json)
        std::cout << result.dump(2) << "\n";
    else
        print_decisions(result);
    return 0;
}
} // namespace cx
