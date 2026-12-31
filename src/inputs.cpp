#include "build_state.hpp"
#include <cctype>
#include <iostream>
#include "native_cxc_profile.hpp"
#include "inputs.hpp"
#include "evidence_scope.hpp"
#include "digest.hpp"
#include "dependency_blocks.hpp"
#include "lookup.hpp"
#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <regex>
#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <fcntl.h>
#endif
#include <sstream>
#include <syncstream>
#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace cx {
struct InputBlocks {
    dependency_blocks::Table<> entries;
};
Inputs::~Inputs() = default;

namespace {
string lookup_key(const string &name) {
#ifdef _WIN32
    if (name.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") == string::npos) {
        string key = name;
        for (auto &c : key)
            if (c >= 'a' && c <= 'z')
                c = static_cast<char>(c - 'a' + 'A');
        return key;
    }
    auto wide = path(name).wstring();
    if (wide.empty())
        return {};
    int size = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, wide.data(),
                             static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr, 0);
    if (!size)
        fail("path", "cannot normalize header name");
    std::wstring upper(size, L' ');
    if (!LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, wide.data(),
                       static_cast<int>(wide.size()), upper.data(), size, nullptr, nullptr, 0))
        fail("path", "cannot normalize header name");
    return u8(Path(upper));
#else
    return name;
#endif
}
string link_identity(const string &name) {
    std::error_code ec;
    auto file = path(name);
    if (!fs::is_symlink(file, ec))
        return "-";
    auto dest = fs::read_symlink(file, ec);
    if (ec)
        return "-";
    auto status = fs::status(file, ec);
    // A regular-file edit changes contents, not what a lookup can find.
    // Its bytes remain in the per-unit digest. Directory targets must still
    // invalidate the index when names are added or removed inside them.
    auto target = fs::is_directory(status) ? file_identity(file)
                                           : std::to_string(static_cast<int>(status.type()));
    return "L:" + hash(u8(dest) + "\n" + target);
}
void observe(string &watch, const string &p, bool link = false) {
    if (p.find_first_of("\t\r\n") != string::npos) {
        watch += '\t';
        return;
    }
    watch += (link ? link_identity(p) : file_identity(p)) + "\t" + p + "\n";
}
bool unchanged(const string &tree, const std::set<string> &paths) {
    // Cache directory listings, never header contents. Parent ctime detects
    // new or removed entries, including formerly absent optional headers.
    if (tree.size() < 66 || tree[64] != '\n')
        return false;
    size_t begin = 65;
    while (begin < tree.size()) {
        auto tab = tree.find('\t', begin), nl = tree.find('\n', begin);
        if (nl == string::npos || tab == string::npos || tab <= begin || tab >= nl)
            return false;
        auto name = tree.substr(tab + 1, nl - tab - 1);
        if (std::none_of(paths.begin(), paths.end(), [&](const auto &base) {
                return name == base || (name.starts_with(base) && name[base.size()] == '/');
            }))
            return false;
        auto recorded = tree.substr(begin, tab - begin);
        if ((recorded.starts_with("L:") ? link_identity(name) : file_identity(name)) != recorded)
            return false;
        begin = nl + 1;
    }
    return true;
}
void list_names(const string &folder, string &result, Inputs *project, int depth = 0,
                string *watch = nullptr, bool *readonly = nullptr) {
    if (watch)
        observe(*watch, folder);
    if (depth > 96)
        fail("path", "include search exceeds the depth limit");
#ifdef _WIN32
    constexpr unsigned DT_DIR = 4, DT_LNK = 10, DT_REG = 8;
    std::vector<std::pair<string, unsigned>> files;
    WIN32_FIND_DATAW e{};
    auto pattern = path(folder) / L"*";
    auto dir = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &e, FindExSearchNameMatch,
                                nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (dir == INVALID_HANDLE_VALUE) {
        if (readonly)
            *readonly = false;
        result += "?" + folder + "\n";
        return;
    }
    do {
        auto name = u8(Path(e.cFileName));
        if (name == "." || name == ".." ||
            ((project || readonly) && (name == ".git" || name == ".cx")))
            continue;
        auto type = (e.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ? DT_LNK
                    : (e.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)   ? DT_DIR
                                                                        : DT_REG;
        files.emplace_back(std::move(name), type);
    } while (FindNextFileW(dir, &e));
    auto error = GetLastError();
    FindClose(dir);
    if (error != ERROR_NO_MORE_FILES)
        fail("path", "cannot enumerate " + folder);
#else
    auto dir = opendir(folder.c_str());
    if (!dir) {
        if (readonly)
            *readonly = false;
        result += "?" + folder + "\n";
        return;
    }
    std::vector<std::pair<string, unsigned>> files;
    while (auto e = readdir(dir)) {
        if (e->d_name[0] == '.' &&
            (e->d_name[1] == 0 || (e->d_name[1] == '.' && e->d_name[2] == 0)))
            continue;
        string name(e->d_name);
        if ((project || readonly) && (name == ".git" || name == ".cx"))
            continue;
        auto type = e->d_type;
        if (type == DT_UNKNOWN) {
            struct stat st{};
            if (fstatat(dirfd(dir), name.c_str(), &st, AT_SYMLINK_NOFOLLOW) == 0)
                type = S_ISDIR(st.st_mode) ? DT_DIR : S_ISLNK(st.st_mode) ? DT_LNK : DT_REG;
        }
        files.emplace_back(std::move(name), type);
    }
    closedir(dir);
#endif
    std::sort(files.begin(), files.end());
    result += '(';
    for (const auto &[name, type] : files) {
        result += name;
        result.push_back('\0');
        if (project) {
            auto &locations = project->names[lookup_key(name)];
#ifdef _WIN32
            // Preserve the original spelling even in case-sensitive subtrees.
            locations += name;
            locations.push_back('\0');
#endif
            locations += folder;
            locations.push_back('\0');
            locations.push_back(static_cast<char>(type));
        }
        if (type == DT_DIR)
            list_names(folder + "/" + name, result, project, depth + 1, watch, readonly);
        if (type == DT_LNK) {
            if (readonly) {
                // Editor queries must never follow a link outside the project.
                *readonly = false;
                continue;
            }
            auto p = folder + "/" + name;
            if (watch)
                observe(*watch, p, true);
            std::error_code e;
            auto link = "@" + u8(fs::read_symlink(path(p), e));
            link += fs::exists(path(p), e) ? "+" : "-";
            result += link;
            if (project)
                project->symlinks += p + link + "\n";
        }
    }
    result += ')';
}
// A project may contain tens of thousands of assets and test inputs. Preserve
// the filename index between invocations, but check every directory and link
// before trusting negative include lookups. File CONTENTS are always rehashed.
struct Listing {
    string bytes;
    size_t pos = 0;
    void append(const string &value) { bytes += std::to_string(value.size()) + "\n" + value; }
    string next() {
        auto end = bytes.find('\n', pos);
        if (end == string::npos || end == pos || end - pos > 10)
            throw std::invalid_argument("index");
        size_t n = 0;
        for (size_t i = pos; i < end; ++i) {
            if (bytes[i] < '0' || bytes[i] > '9')
                throw std::invalid_argument("index");
            n = n * 10 + (bytes[i] - '0');
        }
        pos = end + 1;
        if (n > bytes.size() - pos)
            throw std::invalid_argument("index");
        auto value = bytes.substr(pos, n);
        pos += n;
        return value;
    }
};
bool prior_listing(const Path &file, const string &base, Inputs &state) {
    if (fs::is_symlink(file) || !fs::is_regular_file(file) ||
        fs::file_size(file) > 64 * 1024 * 1024)
        return false;
    try {
        Listing record{read(file)};
        if (record.bytes.size() < 65 || record.bytes.at(64) != '\n' ||
            hash(record.bytes.substr(65)) != record.bytes.substr(0, 64))
            return false;
        record.pos = 65;
        auto watch = record.next();
        if (watch.size() < 67 || watch.find("\t" + base + "\n") == string::npos ||
            !unchanged(watch, {base}))
            return false;
        auto links = record.next();
        std::unordered_map<string, string> names;
        names.reserve(std::min<size_t>(record.bytes.size() / 80, 1000000));
        while (record.pos < record.bytes.size()) {
            auto name = record.next();
            auto value = record.next();
            if (name.empty() || !names.emplace(std::move(name), std::move(value)).second)
                return false;
        }
        state.symlinks = std::move(links);
        state.all_names = watch.substr(0, 64);
        state.project.watch = watch;
        state.project.identity = state.all_names;
        state.names = std::move(names);
        return true;
    } catch (const std::invalid_argument &) {
        return false;
    }
}
void project_listing(const Path &root, Inputs &state) {
    auto base = u8(root);
    auto file =
        artifact(root, "search/" + hash(base) + "-project-v3.list", "project include directories");
    if (prior_listing(file, base, state)) {
        state.project_cached = true;
        return;
    }
    string tree, watch;
    list_names(base, tree, &state, 0, &watch);
    state.all_names = hash(tree);
    state.project.watch = state.all_names + "\n" + watch;
    state.project.identity = state.all_names;
    for (auto &[name, locations] : state.names)
        if (locations.size() > 64)
            locations = hash(locations);
    if (watch.empty() || fs::is_symlink(file))
        return;
    Listing record;
    record.append(state.all_names + "\n" + watch);
    record.append(state.symlinks);
    for (const auto &[name, value] : state.names) {
        record.append(name);
        record.append(value);
    }
    if (record.bytes.size() <= 64 * 1024 * 1024 - 65)
        write(file, hash(record.bytes) + "\n" + record.bytes);
}

} // namespace
string project_names_readonly(const Path &root, bool &complete) {
    string tree;
    complete = true;
    list_names(u8(root), tree, nullptr, 0, nullptr, &complete);
    return hash(tree);
}
bool InputSearchObservation::matches() const {
    return !roots.empty() && watch.size() <= 64 * 1024 * 1024 && unchanged(watch, roots);
}
InputSearchObservation observe_include_directories(const Path &project,
                                                   const std::set<Path> &directories) {
    InputSearchObservation result;
    string names, watch;
    for (const auto &directory : directories) {
        std::error_code error;
        auto actual = fs::canonical(directory, error);
        auto relative = error ? Path{} : actual.lexically_relative(project);
        if (!error && !relative.empty() && *relative.begin() != ".." &&
            *relative.begin() != ".cx" && *relative.begin() != ".git")
            continue; // The project observation already protects these names.
        auto name = u8(directory);
        result.roots.insert(name);
        names += name;
        list_names(name, names, nullptr, 0, &watch);
    }
    result.identity = hash(names);
    if (!result.roots.empty())
        result.watch = result.identity + "\n" + watch;
    return result;
}

struct SemanticInputs::State {
    Json workspace, compiler, pins = Json::object();
    InputSearchObservation project, search, includes;
    bool external = false;
    string id;
    uint64_t bytes = 0;
    void pin(const Path &file, const Json &sha) {
        auto name = u8(file);
        if (!file.is_absolute() || !sha.is_string() || sha.get_ref<const string &>().size() != 64)
            fail("evidence", "invalid semantic input observation");
        if (pins.contains(name)) {
            if (pins.at(name).at("sha256") != sha)
                fail("stale", "compiler actions observed different header contents: " + name);
            return;
        }
        if (pins.size() >= 80000 || !fs::is_regular_file(file))
            fail("evidence", "missing or excessive semantic inputs: " + name);
        auto size = fs::file_size(file);
        if (size > (512ull << 20) || size > (2ull << 30) - bytes)
            fail("evidence", "semantic inputs exceed the validation size limit");
        bytes += size;
        pins[name] = {{"sha256", sha}, {"size", size}, {"canonical", u8(fs::canonical(file))}};
    }
    void validate() const {
        if (!project.matches() || (!search.roots.empty() && !search.matches()) ||
            (!includes.roots.empty() && !includes.matches()))
            fail("stale", "include names changed after the indexed build");
        for (const auto &[name, observed] : pins.items()) {
            try {
                auto file = path(name);
                auto before = file_identity(file);
                if (!fs::is_regular_file(file) ||
                    u8(fs::canonical(file)) != observed.at("canonical").get_ref<const string &>() ||
                    fs::file_size(file) != observed.at("size").get<uint64_t>() ||
                    bounded_file_hash(file, observed.at("size").get<uint64_t>()) !=
                        observed.at("sha256").get_ref<const string &>() ||
                    before != file_identity(file))
                    fail("stale", "input changed after the indexed build: " + name);
            } catch (const internal::Failure &error) {
                if (error.code == "stale")
                    throw;
                fail("stale", "cannot revalidate the indexed input: " + name);
            } catch (const std::exception &) {
                fail("stale", "cannot revalidate the indexed input: " + name);
            }
        }
    }
};
SemanticInputs::SemanticInputs(std::shared_ptr<const State> value) : state(std::move(value)) {}
void SemanticInputs::validate() const { state->validate(); }
const string &SemanticInputs::identity() const { return state->id; }
const Json &SemanticInputs::workspace_inputs() const { return state->workspace; }
bool SemanticInputs::cacheable() const { return state->workspace.value("complete", false); }
Json SemanticInputs::provenance() const {
    return {
        {"format", "cx-semantic-inputs/2"},
        {"factsProtocol", 2},
        {"proof", state->id},
        {"phase", "indexing"},
        {"inputs", state->pins.size()},
        {"externalInputsChecked", state->external},
        {"workspaceComplete", cacheable()},
        {"scope", state->external
                      ? "At index time: this native compiler action's observed local and external "
                        "headers and include names. "
                        "Facts use the top-level compiler's predefined macros and ABI; they are "
                        "not CXC overload decisions."
                      : "At index time: this module build's observed local workspace inputs and "
                        "include names. "
                        "External compiler and standard-library inputs were not fully validated. "
                        "Facts use the top-level compiler's predefined macros and ABI; they are "
                        "not CXC overload decisions."}};
}
std::shared_ptr<const SemanticInputs>
observe_semantic_inputs(const Path &root, const Json &compiler, const Json &workspace,
                        const Json &actual, const InputSearchObservation &project,
                        const InputSearchObservation *search,
                        const InputSearchObservation &includes) {
    if (!workspace.is_object() || !workspace.contains("files"))
        fail("evidence", "the indexed build has no explicit workspace input observations");
    auto state = std::make_shared<SemanticInputs::State>();
    state->workspace = workspace;
    state->compiler = compiler;
    state->project = project;
    state->includes = includes;
    state->external = search != nullptr;
    if (search)
        state->search = *search;
    for (const auto &[name, sha] : workspace.at("files").items())
        state->pin(local(root, name, "observed semantic input"), sha);
    for (const auto &[name, sha] : actual.items())
        state->pin(path(name), sha);
    state->id = hash(Json::array({"semantic-inputs/2", compiler, workspace, state->pins,
                                  project.identity, state->search.identity, includes.identity})
                         .dump());
    state->validate();
    return std::shared_ptr<const SemanticInputs>(new SemanticInputs(std::move(state)));
}

string file_identity(const Path &file) {
#ifdef _WIN32
    if (file.empty())
        return "-";
    HANDLE f = CreateFileW(file.c_str(), FILE_READ_ATTRIBUTES,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return "-";
    BY_HANDLE_FILE_INFORMATION info{};
    FILE_BASIC_INFO basic{};
    bool ok = GetFileInformationByHandle(f, &info) &&
              GetFileInformationByHandleEx(f, FileBasicInfo, &basic, sizeof(basic));
    CloseHandle(f);
    if (!ok)
        return "-";
    return std::to_string(info.dwVolumeSerialNumber) + ":" + std::to_string(info.nFileIndexHigh) +
           ":" + std::to_string(info.nFileIndexLow) + ":" + std::to_string(info.nFileSizeHigh) +
           ":" + std::to_string(info.nFileSizeLow) + ":" +
           std::to_string(basic.LastWriteTime.QuadPart) + ":" +
           std::to_string(basic.ChangeTime.QuadPart);
#else
    struct stat s{};
    if (::stat(file.c_str(), &s) != 0)
        return "-";
    return std::to_string(s.st_dev) + ":" + std::to_string(s.st_ino) + ":" +
           std::to_string(s.st_size) + ":" + std::to_string(s.st_mtim.tv_sec) + ":" +
           std::to_string(s.st_mtim.tv_nsec) + ":" + std::to_string(s.st_ctim.tv_sec) + ":" +
           std::to_string(s.st_ctim.tv_nsec);
#endif
}
Inputs::Inputs(const Path &root, const Compiler &cc, bool background)
    : prefetch_enabled(env("CX_PREFETCH") != "0") {
    if (env("CX_DEPENDENCY_BLOCKS") != "0")
        blocks = std::make_unique<InputBlocks>();
    string settings = u8(root) + "\n" + u8(cc.exe) + "\n" + cc.version + "\n" + cc.frontend_digest +
                      "\n" + cc.driver_digest + "\n";
    std::set<string> paths;
    for (auto name :
         {"CPATH", "CPLUS_INCLUDE_PATH", "C_INCLUDE_PATH", "PATH", "GCC_EXEC_PREFIX",
          "LIBRARY_PATH", "COMPILER_PATH", "SOURCE_DATE_EPOCH", "SDKROOT", "DEPENDENCIES_OUTPUT",
          "LD_LIBRARY_PATH", "LD_PRELOAD", "LANG", "LC_ALL", "AS", "LD", "CXXFLAGS"}) {
        auto value = env(name);
        settings += string(name) + "=" + value + "\n";
        if (string(name).contains("INCLUDE_PATH") || string(name) == "CPATH") {
            std::istringstream search(value);
            string part;
            while (std::getline(search, part, path_separator))
                if (!part.empty() && path(part).is_absolute())
                    paths.insert(part);
        }
    }
    // Cache the compiler's system search paths. Never consult a project-supplied compiler flag.
    const bool independent_native = native_cxc_sdk(cc);
    auto identity = hash(settings + file_identity(cc.exe) +
        (independent_native ? string("native-source-only/no-default-includes/1") :
            file_identity("/usr/include") + file_identity("/usr/lib/gcc") +
            file_identity("/usr/lib/clang") + file_identity("/usr/local/include")));
    auto record = artifact(root, "search/" + identity, "system include list");
    string config;
    if (independent_native) {
        // The independent source-only invocation explicitly disables SDK
        // default include roots. The project/declared paths still enter the
        // normal namespace and depfile tracking; no GNU include probe.
    } else if (fs::is_regular_file(record))
        config = read(record);
    else {
        auto r = run_process(cc.exe, {"-E", "-v", "-x", "c++", "-"}, root);
        if (r.status)
            fail("compiler", "cannot query compiler include search paths");
        std::istringstream lines(r.err);
        string line;
        while (std::getline(lines, line))
            if (line.starts_with(" ") && path(trim(line)).is_absolute()) {
                auto dir = path(trim(line));
                if (fs::is_directory(dir))
                    config += u8(fs::canonical(dir)) + "\n";
            }
        if (config.empty())
            fail("compiler", "compiler did not report any system include directory");
        write(record, config);
    }
    std::istringstream stream(config);
    string line;
    while (std::getline(stream, line))
        if (!line.empty() && path(line).is_absolute() && path(line) != path(line).root_path())
            paths.insert(line);
    // Metadata changes invalidate the search-path *probe*. Once it has
    // re-run and verified CXC's driver and frontend bytes, a touch or a
    // byte-identical toolchain restore need not invalidate every object.
    // Other compiler families do not always provide these content hashes.
    if (independent_native) {
        environment = hash(settings + identity + "native-source-only/1");
    } else if (cc.family == "cxc" && !cc.driver_digest.empty() && !cc.frontend_digest.empty()) {
        auto assembler = binary(cc.exe.parent_path() / "as");
        auto pass = fs::is_regular_file(assembler) ? file_hash(assembler) : identity;
        environment = hash("cxc-inputs-v2\n" + settings + config + pass);
    } else if (cc.wasm && !cc.target_id.empty()) {
        // target_bundle checks the Wasm tools against the pinned manifest.
        // Keep the probe sensitive to metadata, the build to verified bytes.
        environment = hash("wasm-inputs-v1\n" + settings + config + cc.target_id);
    } else
        environment = hash(settings + config + identity);
    search.roots = paths;
    project.roots.insert(u8(root));
    auto prepare = [this, root, paths = std::move(paths)] {
        auto started = std::chrono::steady_clock::now();
        string dirs;
        if (root == root.root_path()) {
            // Never traverse an entire mount namespace for a single source in /.
            symlinks = nonce();
            all_names = symlinks;
        } else
            project_listing(root, *this);
        dirs = symlinks;
        auto tree = artifact(root, "search/" + hash(environment + symlinks) + "-v1.tree",
                             "system include directories");
        if (fs::is_regular_file(tree) && !fs::is_symlink(tree)) {
            auto listing = read(tree);
            if (unchanged(listing, paths)) {
                directories = listing.substr(0, 64);
                search.watch = listing;
                system_cached = true;
            }
        }
        if (!system_cached) {
            Strings nested;
            string watch;
            for (auto &dir : paths) {
                // Avoid counting the same subtree twice, e.g. /usr/include/c++/16.
                if (std::any_of(nested.begin(), nested.end(),
                                [&](const string &known) { return dir.starts_with(known + "/"); }))
                    continue;
                nested.push_back(dir);
                dirs += dir;
                list_names(dir, dirs, nullptr, 0, &watch);
            }
            directories = hash(dirs);
            search.watch = directories + "\n" + watch;
            if (!watch.empty())
                write(tree, directories + "\n" + watch);
        }
        search.identity = directories;
        scan_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started)
                .count();
    };
    if (background)
        scan = std::async(std::launch::async, std::move(prepare));
    else
        prepare();
}
string Inputs::digest(const string &name) {
    auto &part = parts.at(std::hash<string>{}(name) % parts.size());
    std::scoped_lock lock(part.lock);
    if (auto it = part.digests.find(name); it != part.digests.end()) {
        ++hits;
        return it->second;
    }
    ++reads;
    std::error_code ec;
    if (!fs::is_regular_file(path(name), ec))
        return {};
    auto value = file_hash(path(name));
    part.digests.emplace(name, value);
    return value;
}
// Header search can change when a new file shadows a previously found header,
// or a formerly false __has_include begins to succeed. Protect those lookups,
// while allowing unrelated log files to appear in the project. For computed
// existence tests retain the complete directory snapshot.
string Inputs::guard(const string &file, const string &contents) const {
    string result;
    auto track = [&](const string &name) {
        auto it = names.find(lookup_key(name));
        if (it != names.end())
            result += name + ":" + it->second + "\n";
    };
    track(u8(path(file).filename()));
    Strings queries;
    switch (lookup::queries(contents, queries)) {
    case lookup::Scope::tree:
        return all_names;
    case lookup::Scope::volatile_input:
        return nonce();
    case lookup::Scope::names:
        for (const auto &query : queries)
            track(u8(path(query).filename()));
    }
    return result.empty() ? string{} : hash(result);
}
string Inputs::input_digest(const string &name) {
    auto &part = parts.at(std::hash<string>{}(name) % parts.size());
    std::scoped_lock lock(part.lock);
    if (auto it = part.guards.find(name); it != part.guards.end()) {
        ++hits;
        return it->second;
    }
    std::error_code ec;
    if (!fs::is_regular_file(path(name), ec))
        return {};
    ++reads;
    auto contents = read(path(name));
    auto value = hash(contents);
    auto evidence = guard(name, contents);
    if (verbose && !evidence.empty())
        std::osyncstream(std::cerr) << "  Input   " << name
                               << (evidence == all_names ? " (computed lookup) "
                                                         : " (header candidates) ")
                               << evidence.substr(0, 12) << "\n";
    auto key = value + evidence;
    part.digests.emplace(name, value);
    part.guards.emplace(name, key);
    return key;
}
namespace {
// A calendar token is not a filesystem path. Depfiles are normalized to
// absolute paths, so this synthetic first line cannot alias a real header.
using dependency_blocks::calendar_token;
string calendar_day() {
    auto now = std::time(nullptr);
    std::tm local{}, utc{};
#ifdef _WIN32
    if (now == std::time_t(-1) || localtime_s(&local, &now) || gmtime_s(&utc, &now))
#else
    if (now == std::time_t(-1) || !localtime_r(&now, &local) || !gmtime_r(&now, &utc))
#endif
        return {};
    // Some toolchains choose UTC when building reproducibly. Track both
    // calendars and keep SOURCE_DATE_EPOCH as a separate environment input.
    return std::to_string(local.tm_year) + "/" + std::to_string(local.tm_yday) + "/" +
           std::to_string(utc.tm_year) + "/" + std::to_string(utc.tm_yday);
}
bool only_date(const string &diagnostic, const Path &cwd) {
    if (diagnostic.contains("__TIME__") || diagnostic.contains("__TIMESTAMP__"))
        return false;
    // The Clang warning text is identical for several macros. Check the
    // actual source token at every diagnostic location. A paste, indirect
    // expansion or unknown coordinate must not produce a date-only receipt.
    static const std::regex location(R"(^(.+):([0-9]{1,9}):([0-9]{1,9}): .*[-]Wdate-time.*$)");
    std::istringstream warnings(diagnostic);
    size_t count = 0;
    for (string row; std::getline(warnings, row);) {
        if (row.ends_with('\r'))
            row.pop_back();
        if (!row.contains("date-time"))
            continue;
        std::smatch match;
        if (!std::regex_match(row, match, location))
            return false;
        auto file = cwd / path(match[1].str());
        std::error_code ec;
        if (!fs::is_regular_file(file, ec))
            return false;
        std::ifstream source(file);
        auto line = std::stoul(match[2].str()), column = std::stoul(match[3].str());
        string text;
        for (size_t i = 0; i < line; ++i)
            if (!std::getline(source, text))
                return false;
        if (!line || !column || column > text.size() ||
            text.compare(column - 1, 8, "__DATE__") != 0)
            return false;
        ++count;
    }
    return count > 0;
}
} // namespace
string dated_inputs(string deps, const string &diagnostics, const Path &cwd, const string &before) {
    if (deps.empty() || diagnostics.contains("__TIMESTAMP__") || diagnostics.contains("__TIME__"))
        return {};
    if (!diagnostics.contains("date-time"))
        return deps;
    if (before.empty() || before != calendar_day() || !only_date(diagnostics, cwd))
        return {};
    return string(calendar_token) + "/" + before + "\n" + deps;
}
string calendar_before() { return calendar_day(); }
string Inputs::key(const string &identity, const string &deps) {
    if (deps.empty()) {
        observed_complete.store(false, std::memory_order_relaxed);
        return {};
    }
    string sum = identity + environment + directories;
    sum.reserve(sum.size() + deps.size() * 2);
    dependency_blocks::Statistics stats;
    auto lookup = [this](const string &name) { return input_digest(name); };
    auto table = blocks ? &blocks->entries : nullptr;
    bool complete = dependency_blocks::append(sum, deps, table, lookup, calendar_day, stats);
    if (stats.hits) {
        block_hits.fetch_add(stats.hits, std::memory_order_relaxed);
        reused_paths.fetch_add(stats.reused, std::memory_order_relaxed);
        hits.fetch_add(stats.reused, std::memory_order_relaxed);
    }
    if (stats.misses)
        block_misses.fetch_add(stats.misses, std::memory_order_relaxed);
    if (!complete) {
        observed_complete.store(false, std::memory_order_relaxed);
        return {};
    }
    return hash(sum);
}
Json Inputs::observed(const string &deps) {
    if (deps.empty() || deps.size() > 64 * 1024 * 1024)
        fail("evidence", "a complete, bounded compiler dependency record is required");
    Json result = Json::object();
    std::istringstream paths(deps);
    for (string name; std::getline(paths, name);) {
        if (name.empty() || !path(name).is_absolute() || result.size() >= 80000)
            fail("evidence", "incomplete or volatile compiler dependency evidence");
        auto &part = parts.at(std::hash<string>{}(name) % parts.size());
        std::scoped_lock lock(part.lock);
        auto found = part.digests.find(name);
        if (found == part.digests.end() || found->second.size() != 64)
            fail("evidence", "compiler input was not observed by this action: " + name);
        result[name] = found->second;
    }
    if (result.empty())
        fail("evidence", "the compiler action has no observed inputs");
    return result;
}
void Inputs::prefetch(const Path &file) {
    if (!prefetch_enabled)
        return;
#ifdef _WIN32
    auto input = CreateFileW(
        file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (input == INVALID_HANDLE_VALUE)
        return;
    LARGE_INTEGER size{};
    if (GetFileSizeEx(input, &size) && size.QuadPart > 0) {
        auto mapping = CreateFileMappingW(input, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (mapping) {
            auto bytes = static_cast<SIZE_T>(std::min<LONGLONG>(size.QuadPart, 256 * 1024));
            if (auto ptr = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, bytes)) {
                WIN32_MEMORY_RANGE_ENTRY memory{ptr, bytes};
                if (PrefetchVirtualMemory(GetCurrentProcess(), 1, &memory, 0))
                    ++prefetched;
                UnmapViewOfFile(ptr);
            }
            CloseHandle(mapping);
        }
    }
    CloseHandle(input);
#else
    int fd = open(file.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
    if (fd < 0)
        return;
    if (posix_fadvise(fd, 0, 256 * 1024, POSIX_FADV_WILLNEED) == 0)
        ++prefetched;
    close(fd);
#endif
}
string dependencies(const Path &depfile, const Path &cwd) {
    auto text = read(depfile);
    if (text.contains('\0') || u8(cwd).find_first_of("\r\n") != string::npos)
        return {};
    auto sep = text.find(": ");
    if (sep == string::npos)
        return {};
    string token, inputs;
    auto flush = [&] {
        if (token.empty())
            return;
        auto file = path(token);
        if (!file.is_absolute())
            file = cwd / file;
        // Preserve spelling across symlinks and "..". Collapsing them can point to another file.
        inputs += u8(file) + "\n";
        token.clear();
    };
    for (size_t i = sep + 1; i < text.size(); i++) {
        char c = text[i];
        // Only escaped line continuations may precede another record.
        // A second target or a literal newline cannot be encoded unambiguously.
        if (c == '\n' || c == '\r') {
            if (text.find_first_not_of(" \t\r\n", i) != string::npos)
                return {};
            break;
        }
        if (c == '\\' && i + 1 < text.size()) {
            auto next = text[++i];
            if (next == '\n') {
                flush();
                continue;
            }
            if (next == '\r' && i + 1 < text.size() && text[i + 1] == '\n') {
                ++i;
                flush();
                continue;
            }
            if (next != ' ' && next != '#' && next != '\\' && next != '\t')
                token += '\\';
            token += next;
        } else if (c == '$' && i + 1 < text.size() && text[i + 1] == '$') {
            token += '$';
            ++i;
        } else if (std::isspace(static_cast<unsigned char>(c)))
            flush();
        else
            token += c;
    }
    flush();
    return inputs;
}
Receipt Receipt::load(const Path &file) {
    Receipt result;
    if (!fs::is_regular_file(file) || fs::is_symlink(file))
        return result;
    string text = read(file);
    size_t pos = 0;
    for (string *s : {&result.id, &result.dirs, &result.key, &result.output}) {
        auto end = text.find('\n', pos);
        if (end == string::npos || end - pos != 64)
            return Receipt{};
        *s = text.substr(pos, 64);
        pos = end + 1;
    }
    auto check = text.find('\n', pos);
    if (check == string::npos)
        return Receipt{};
    result.deps = text.substr(check + 1);
    if (hash(text.substr(0, pos) + result.deps) != text.substr(pos, check - pos))
        return Receipt{};
    return result;
}
void Receipt::save(const Path &file) const {
    string head = id + "\n" + dirs + "\n" + key + "\n" + output + "\n";
    write(file, head + hash(head + deps) + "\n" + deps);
}
void Receipt::remember(const Path &file, const Receipt &previous, bool keep_keys) const {
    // An edit which changes the dependency set must not evict the only map
    // back to the earlier action. Keep bounded maps, not duplicate objects.
    if (!previous.id.empty() && (previous.id != id || previous.dirs != dirs ||
                                 previous.deps != deps || (keep_keys && previous.key != key))) {
        auto old = previous;
        for (unsigned n = 0; n < history_limit && !old.id.empty(); ++n) {
            Path slot = file;
            slot += ".last" + std::to_string(n);
            auto next = load(slot);
            old.save(slot);
            if (next.key == key || next.key == old.key)
                break;
            old = std::move(next);
        }
    }
    save(file);
}
} // namespace cx
