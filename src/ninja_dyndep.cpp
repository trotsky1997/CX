// SPDX-License-Identifier: Apache-2.0
#include "ninja_dyndep.hpp"

namespace cx::migration::ninja {
namespace {

bool space(char c) { return c == ' ' || c == '\t'; }

struct LogicalLine {
    string text;
    std::vector<Location> positions;
    Location end;
    bool indented = false;

    Location at(size_t i) const {
        return i < positions.size() ? positions[i] : end;
    }
};

std::vector<LogicalLine> logical_lines(std::string_view text, const string &file) {
    std::vector<LogicalLine> result;
    LogicalLine line;
    int row = 1, col = 1;
    bool continued = false;
    for (size_t i = 0; i < text.size();) {
        char c = text[i];
        Location here{file, row, col};
        if (c == '\0') here.error("NUL in dyndep file", "syntax");
        size_t newline = c == '\n' ? 1 :
            c == '\r' && i + 1 < text.size() && text[i + 1] == '\n' ? 2 : 0;
        if (c == '\r' && !newline) here.error("bare carriage return", "syntax");
        if (newline) {
            line.end = here;
            result.push_back(std::move(line));
            line = {};
            i += newline;
            ++row;
            col = 1;
            continued = false;
            continue;
        }
        if (continued && space(c)) {
            ++i;
            ++col;
            continue;
        }
        continued = false;
        if (c == '$' && i + 1 < text.size()) {
            size_t nl = text[i + 1] == '\n' ? 1 :
                text[i + 1] == '\r' && i + 2 < text.size() && text[i + 2] == '\n' ? 2 : 0;
            if (nl) {
                i += 1 + nl;
                ++row;
                col = 1;
                continued = true;
                if (i == text.size()) here.error("unfinished dyndep continuation", "syntax");
                continue;
            }
            // Preserve escape pairs so a second dollar cannot start a continuation.
            char next = text[i + 1];
            if (next == '$' || next == ' ' || next == ':') {
                line.text += c;
                line.positions.push_back(here);
                line.text += next;
                line.positions.push_back({file, row, col + 1});
                i += 2;
                col += 2;
                continue;
            }
        }
        if (line.text.empty()) line.indented = space(c);
        line.text += c;
        line.positions.push_back(here);
        ++i;
        ++col;
    }
    if (!line.text.empty()) {
        line.end = {file, row, col};
        result.push_back(std::move(line));
    }
    return result;
}

struct Token {
    string text;
    Location at;
    bool symbol = false;
};

std::vector<Token> lex(const LogicalLine &line) {
    std::vector<Token> out;
    for (size_t i = 0; i < line.text.size();) {
        char c = line.text[i];
        if (space(c)) { ++i; continue; }
        if (c == ':' || c == '|') {
            out.push_back({string(1, c), line.at(i++), true});
            continue;
        }
        Token word{"", line.at(i), false};
        while (i < line.text.size()) {
            c = line.text[i];
            if (space(c) || c == ':' || c == '|') break;
            if (c == '$') {
                const auto at = line.at(i++);
                if (i == line.text.size()) at.error("unfinished Ninja escape", "syntax");
                c = line.text[i++];
                if (c != '$' && c != ' ' && c != ':')
                    at.error("variables and invalid escapes are unsupported in dyndep paths", "syntax");
            } else ++i;
            word.text += c;
        }
        out.push_back(std::move(word));
    }
    return out;
}

// Returns the start of the value, with trailing horizontal whitespace removed.
std::pair<size_t, size_t> assignment(const LogicalLine &line, size_t start,
                                     const string &key) {
    size_t i = start;
    while (i < line.text.size() && space(line.text[i])) ++i;
    if (line.text.compare(i, key.size(), key) != 0)
        line.at(i).error("expected " + key + " binding", "syntax");
    i += key.size();
    while (i < line.text.size() && space(line.text[i])) ++i;
    if (i == line.text.size() || line.text[i] != '=')
        line.at(i).error("expected '=' after " + key, "syntax");
    ++i;
    while (i < line.text.size() && space(line.text[i])) ++i;
    size_t end = line.text.size();
    while (end > i && space(line.text[end - 1])) --end;
    return {i, end};
}

DyndepRecord build_record(const LogicalLine &line) {
    const auto tokens = lex(line);
    size_t i = 0;
    auto take = [&](const string &text, bool symbol) {
        if (i == tokens.size()) line.end.error("expected '" + text + "'", "syntax");
        const auto &t = tokens[i++];
        if (t.text != text || t.symbol != symbol)
            t.at.error("expected '" + text + "'", "syntax");
    };
    auto take_path = [&]() -> DyndepPath {
        if (i == tokens.size()) line.end.error("expected dyndep path", "syntax");
        const auto &t = tokens[i++];
        if (t.symbol || t.text.empty()) t.at.error("expected dyndep path", "syntax");
        return {t.text, t.at};
    };
    DyndepRecord record;
    record.at = line.at(0);
    take("build", false);
    record.output = take_path();
    if (i < tokens.size() && tokens[i].symbol && tokens[i].text == "|") {
        ++i;
        record.implicit_outputs.push_back(take_path());
        while (i < tokens.size() && !tokens[i].symbol)
            record.implicit_outputs.push_back(take_path());
    }
    take(":", true);
    take("dyndep", false);
    if (i < tokens.size()) {
        take("|", true);
        record.implicit_inputs.push_back(take_path());
        while (i < tokens.size()) record.implicit_inputs.push_back(take_path());
    }
    return record;
}

} // namespace

DyndepFile parse_dyndep(std::string_view text, const string &filename) {
    DyndepFile result;
    bool version = false;
    bool can_restat = false;
    std::set<string> outputs;
    for (const auto &line : logical_lines(text, filename)) {
        auto first = line.text.find_first_not_of(" \t");
        if (first == string::npos || line.text[first] == '#') continue;
        if (line.indented) {
            if (!can_restat) line.at(first).error("unexpected dyndep indentation", "syntax");
            auto [begin, end] = assignment(line, first, "restat");
            if (line.text.substr(begin, end - begin) != "1")
                line.at(begin).error("expected restat = 1", "syntax");
            auto &record = result.records.back();
            record.restat = true;
            record.restat_at = line.at(first);
            can_restat = false;
            continue;
        }
        can_restat = false;
        if (!version) {
            auto [begin, end] = assignment(line, first, "ninja_dyndep_version");
            auto value = line.text.substr(begin, end - begin);
            if (value != "1" && value != "1.0")
                line.at(begin).error("unsupported Ninja dyndep version", "version");
            result.version_at = line.at(first);
            version = true;
            continue;
        }
        auto record = build_record(line);
        auto declare = [&](const DyndepPath &p) {
            if (!outputs.insert(p.name).second)
                p.at.error("duplicate dyndep output " + p.name, "duplicate");
        };
        declare(record.output);
        for (const auto &p : record.implicit_outputs) declare(p);
        result.records.push_back(std::move(record));
        can_restat = true;
    }
    if (!version) Location{filename}.error("missing ninja_dyndep_version", "version");
    return result;
}

std::vector<BoundDyndep> bind_dyndep(
    const DyndepFile &dyndep, const File &file,
    const std::vector<std::shared_ptr<const Edge>> &expected) {
    std::set<const Edge *> remaining;
    for (const auto &edge : expected) {
        if (!edge || edge->phony() || edge->outputs.empty())
            dyndep.version_at.error("invalid expected dyndep edge", "edge");
        auto found = file.by_output.find(edge->outputs.front());
        if (found == file.by_output.end() || found->second.get() != edge.get() ||
            !remaining.insert(edge.get()).second)
            edge->at.error("expected edge is absent or repeated", "edge");
    }
    std::set<string> added;
    std::vector<BoundDyndep> result;
    for (const auto &record : dyndep.records) {
        auto name = normalize(record.output.name, record.output.at);
        auto found = file.by_output.find(name);
        if (found == file.by_output.end())
            record.output.at.error("unknown dyndep output " + name, "edge");
        auto edge = found->second;
        if (!remaining.erase(edge.get()))
            record.output.at.error("unexpected or repeated dyndep edge " + name, "edge");
        for (const auto &output : record.implicit_outputs) {
            auto normalized = normalize(output.name, output.at);
            if (file.by_output.contains(normalized) || !added.insert(normalized).second)
                output.at.error("duplicate graph output " + normalized, "duplicate");
        }
        result.push_back({edge, record});
    }
    if (!remaining.empty())
        (*remaining.begin())->at.error("missing dyndep record for expected edge", "edge");
    return result;
}

File materialize_dyndep(Context& ctx, const File& original) {
    File file=original;
    file.edges.clear(); file.by_output.clear();
    std::map<const Edge*,std::shared_ptr<Edge>> copies;
    auto copy=[&](const std::shared_ptr<Edge>& edge) {
        if (!copies.contains(edge.get())) {
            auto owned=std::make_shared<Edge>(*edge);
            copies.emplace(edge.get(),owned); file.edges.push_back(owned);
        }
        return copies.at(edge.get());
    };
    for (const auto& edge : original.edges) copy(edge);
    for (const auto& [name,edge] : original.by_output) file.by_output.emplace(name,copy(edge));
    auto full=[&](const string& name){return (ctx.build/path(name)).lexically_normal();};
    std::map<string,std::vector<std::shared_ptr<const Edge>>> expected;
    for (const auto& edge : file.edges) {
        const auto name=edge->get("dyndep",false);
        if (!name.empty() && edge->dyndep_material.empty()) expected[u8(full(normalize(name,edge->binding_origin("dyndep"))))].push_back(edge);
    }
    std::set<string> loaded;
    auto load=[&](const Edge& selected) {
        const auto at=selected.binding_origin("dyndep");
        const auto name=normalize(selected.get("dyndep",false),at);
        const auto input=full(name);
        const auto key=u8(input);
        if (!loaded.insert(key).second) return;
        if (!inside(ctx.build,input) || input==ctx.build)
            at.error("dyndep material must stay inside the declared Ninja build tree","dyndep-path");
        for (const auto& edge : expected.at(key)) {
            bool declared=false;
            for (const auto* group : {&edge->inputs,&edge->implicit,&edge->order})
                for (const auto& dependency : *group) if (full(dependency)==input) declared=true;
            if (!declared) edge->binding_origin("dyndep").error("the dyndep binding must name a declared explicit, implicit or order-only input","dyndep-input");
        }
        string body;
        try { body=ctx.load(input,at); }
        catch (const internal::Failure& error) {
            if (error.code=="migration-missing")
                at.error("dyndep material is not available locally: "+name+"; no scan or producer recipe was executed","dyndep-missing");
            throw;
        }
        const auto parsed=parse_dyndep(body,ctx.name(input));
        const auto bound=bind_dyndep(parsed,file,expected.at(key));
        string material;
        if (inside(ctx.root,input)) material=u8(input.lexically_relative(ctx.root));
        else {
            material="cx-generated/ninja/"+file.profile+"/dyndep/"+u8(input.lexically_relative(ctx.build));
            ctx.emit(material,body,at);
        }
        file.dyndep_materials[name]=material;
        file.dyndep_materials[u8(input.lexically_relative(ctx.build))]=material;
        file.dyndep_materials[key]=material;
        for (const auto& edge : expected.at(key))
            file.dyndep_materials[normalize(edge->get("dyndep",false),edge->binding_origin("dyndep"))]=material;
        for (const auto& binding : bound) {
            const auto output=normalize(binding.record.output.name,binding.record.output.at);
            auto edge=file.by_output.at(output);
            Json added_inputs=Json::array(), added_outputs=Json::array();
            for (const auto& added : binding.record.implicit_outputs) {
                ctx.tick(added.at);
                const auto normalized=normalize(added.name,added.at);
                if (!inside(ctx.build,full(normalized)))
                    added.at.error("dyndep output leaves the declared Ninja build tree","dyndep-path");
                unique_add(edge->implicit_outputs,normalized);
                edge->dyndep_outputs[normalized]=added.at;
                file.by_output.emplace(normalized,edge);
                added_outputs.push_back({{"path",normalized},{"origin",added.at.data()}});
            }
            for (const auto& added : binding.record.implicit_inputs) {
                ctx.tick(added.at);
                const auto normalized=normalize(added.name,added.at);
                unique_add(edge->implicit,normalized);
                edge->dyndep_inputs[normalized]=added.at;
                added_inputs.push_back({{"path",normalized},{"origin",added.at.data()}});
            }
            if (binding.record.restat) {
                edge->local["restat"]="1";
                edge->local_origins["restat"]=*binding.record.restat_at;
            }
            edge->dyndep_material={{"file",ctx.name(input)},{"material",material},
                {"bindingOrigin",edge->binding_origin("dyndep").data()},{"versionOrigin",parsed.version_at.data()},
                {"recordOrigin",binding.record.at.data()},{"outputOrigin",binding.record.output.at.data()},
                {"implicitInputs",added_inputs},{"implicitOutputs",added_outputs},
                {"restat",!edge->get("restat",false).empty()},
                {"mode","existing-local-material"},{"producerExecuted",false}};
            if (binding.record.restat_at) edge->dyndep_material["restatOrigin"]=binding.record.restat_at->data();
        }
        ctx.note("Existing local Ninja dyndep material was bound to graph edges. No scan recipe ran; a future change of dynamic dependencies requires re-migration.");
    };
    std::set<const Edge*> active, done;
    std::function<void(const std::shared_ptr<Edge>&)> visit=[&](const std::shared_ptr<Edge>& edge) {
        if (done.contains(edge.get())) return;
        if (!active.insert(edge.get()).second || active.size()>128)
            edge->at.error("cycle in the selected Ninja dyndep dependency closure","cycle");
        const auto name=edge->get("dyndep",false);
        if (!name.empty()) {
            if (edge->phony()) edge->binding_origin("dyndep").error("phony edges cannot load dyndep material","dyndep-edge");
            if (!edge->validations.empty()) edge->binding_origin("dyndep").error("dyndep combined with Ninja validations needs an explicit native rule","dyndep-validation");
            if (edge->dyndep_material.empty()) load(*edge);
        }
        for (const auto& [input,origin] : edge->dyndep_inputs) {
            const auto extension=lower(u8(path(input).extension()));
            if (extension==".pcm" || extension==".ifc" || extension==".gcm" || extension==".mod" || extension==".smod")
                origin.error("dyndep BMI/header-unit material has no explicit native module provider: "+input,"dyndep-module");
        }
        for (const auto* group : {&edge->inputs,&edge->implicit,&edge->order})
            for (const auto& dependency : *group) {
                ctx.tick(edge->at);
                if (file.dyndep_materials.contains(dependency)) continue;
                const auto producer=file.by_output.find(dependency);
                if (producer!=file.by_output.end()) {
                    if (active.contains(producer->second.get())) {
                        const auto origin=edge->dyndep_inputs.find(dependency);
                        (origin==edge->dyndep_inputs.end()?edge->at:origin->second).error("dyndep introduces a dependency cycle through "+dependency,"cycle");
                    }
                    visit(producer->second);
                }
            }
        active.erase(edge.get()); done.insert(edge.get());
    };
    auto roots=ctx.opts.migration_targets.empty()?file.defaults:ctx.opts.migration_targets;
    if (roots.empty()) {
        std::set<string> consumed;
        for (const auto& edge : file.edges)
            for (const auto* group : {&edge->inputs,&edge->implicit,&edge->order}) consumed.insert(group->begin(),group->end());
        for (const auto& edge : file.edges)
            if (!edge->outputs.empty() && !consumed.contains(edge->outputs.front())) roots.push_back(edge->outputs.front());
    }
    for (const auto& root : roots) {
        const auto found=file.by_output.find(normalize(root,Location{ctx.entry}));
        if (found!=file.by_output.end()) visit(found->second);
    }
    return file;
}

} // namespace cx::migration::ninja
