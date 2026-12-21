# SPDX-License-Identifier: Apache-2.0
"""Local CX Formal projects. Only init/lock may probe unpinned host tools."""
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path, PurePosixPath, PureWindowsPath
import platform
import re
import shutil
import stat
import subprocess
import tempfile
import tomllib


class ConfigError(Exception):
    pass


DEFAULTS = {"allowed_axioms": ["propext", "Classical.choice", "Quot.sound"],
            "timeout_seconds": 120, "jobs": 2}
LIMITS = {"jobs": 256, "timeout_seconds": 86400, "memory_mb": 1048576,
          "output_bytes": 1 << 30, "max_heartbeats": 1 << 40, "max_attempts": 10000,
          "min_speedup_percent": 100}
NAME = re.compile(r"[A-Za-z_][A-Za-z0-9_']*(?:\.[A-Za-z_][A-Za-z0-9_']*)*")
VERSION = r"4\.\d+\.\d+(?:-[A-Za-z0-9.-]+)?"
MANIFEST = "lake-manifest.json"
HIDDEN = {".git", ".lake", ".cx"}
SCAFFOLD = {
    "Spec.lean": """namespace Spec
def satAdd (a b : Nat) : Nat := min (a + b) 255
def addBound : Prop := ∀ a b : Nat, satAdd a b ≤ 255
end Spec
""",
    "Proofs.lean": """import Spec
namespace Proofs
theorem addBound : Spec.addBound := by
  intro a b
  exact Nat.min_le_right _ _
end Proofs
""",
    "obligations.toml": """version = 1

[policy]
allowed_axioms = ["propext", "Classical.choice", "Quot.sound"]
timeout_seconds = 120
jobs = 2

[[obligation]]
id = "add.bound"
statement = "Spec.addBound"
theorem = "Proofs.addBound"
minimum = "model"
""",
}


def _encode(obj):
    return (json.dumps(obj, ensure_ascii=False, sort_keys=True, separators=(",", ":")) + "\n").encode()


def _hash(obj):
    return hashlib.sha256(_encode(obj)).hexdigest()


def _digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def _linked(path):
    # Windows junctions are mount-point reparse records, not symlinks.
    # Path.is_junction is unavailable on the supported Python 3.11.
    if os.name != "nt":
        return path.is_symlink()
    try:
        return path.lstat().st_reparse_tag in (stat.IO_REPARSE_TAG_MOUNT_POINT,
                                                stat.IO_REPARSE_TAG_SYMLINK)
    except FileNotFoundError:
        return False


def _local(root, name, *, parent=False):
    if (not isinstance(name, str) or not name or name == "." or name.startswith("/") or
            PurePosixPath(name).as_posix() != name or re.search(r'[\\:\x00-\x1f<>|"?*]', name) or
            any(part.lower() in HIDDEN or (part == ".." and not parent) or
                (part != ".." and (part.endswith((" ", ".")) or PureWindowsPath(part).is_reserved()))
                for part in name.split("/"))):
        raise ConfigError(f"invalid project path {name!r}")
    current = root
    for part in name.split("/"):
        current /= part
        if _linked(current):
            raise ConfigError(f"aliased project path {name}")
    path = Path(os.path.abspath(root / name))
    if path.resolve() != path or (root / name).resolve() != path:
        raise ConfigError(f"aliased project path {name}")
    return path


def _read(path):
    if path.is_symlink() or not path.is_file():
        raise ConfigError(f"missing or nonregular input {path.name}")
    return path.read_text(encoding="utf-8")


def _toml(path):
    try:
        return tomllib.loads(_read(path))
    except ValueError as error:
        raise ConfigError(f"invalid {path.name}: {error}") from error


def _json(path):
    def fields(pairs):
        result = dict(pairs)
        if len(result) != len(pairs):
            raise ConfigError(f"duplicate key in {path.name}")
        return result

    try:
        result = json.loads(_read(path), object_pairs_hook=fields)
    except ValueError as error:
        raise ConfigError(f"invalid {path.name}: {error}") from error
    if not isinstance(result, dict):
        raise ConfigError(f"invalid {path.name}")
    return result


def _obligations(path):
    data = _toml(path)
    if type(data.get("version")) is not int or data["version"] != 1:
        raise ConfigError("expected obligations version 1")
    if set(data) - {"version", "policy", "obligation"}:
        raise ConfigError("unknown obligations section")
    raw = data.get("policy", {})
    if not isinstance(raw, dict) or set(raw) - ({"allowed_axioms"} | LIMITS.keys()):
        raise ConfigError("unknown formal policy field")
    policy = {**DEFAULTS, **raw}
    allowed = policy["allowed_axioms"]
    if (not isinstance(allowed, list) or
            any(not isinstance(n, str) or not NAME.fullmatch(n) or
                n in ("sorryAx", "Lean.ofReduceBool", "Lean.ofReduceNat", "Lean.trustCompiler") for n in allowed) or
            len(set(allowed)) != len(allowed)):
        raise ConfigError("invalid allowed_axioms")
    for key, limit in LIMITS.items():
        lower = 0 if key == "min_speedup_percent" else 1
        if key in policy and (type(policy[key]) is not int or not lower <= policy[key] <= limit):
            raise ConfigError(f"invalid policy.{key}")
    rows = data.get("obligation")
    if not isinstance(rows, list) or not rows:
        raise ConfigError("expected one or more [[obligation]] entries")
    ids = set()
    for row in rows:
        if (not isinstance(row, dict) or not isinstance(row.get("id"), str) or
                not re.fullmatch(r"[A-Za-z0-9._-]+", row["id"]) or row["id"] in ids):
            raise ConfigError("invalid or duplicate obligation ID")
        ids.add(row["id"])
        for field in ("statement", "theorem"):
            if not isinstance(row.get(field), str) or not NAME.fullmatch(row[field]):
                raise ConfigError(f"invalid {field} for {row['id']}")
        if row.setdefault("minimum", "model") not in ("model", "bound", "source", "transform"):
            raise ConfigError(f"invalid minimum for {row['id']}")
        if "binding" in row and not isinstance(row["binding"], dict):
            raise ConfigError(f"invalid binding for {row['id']}")
    return rows, policy


def _workspace(root):
    for ancestor in root.parents:
        config = ancestor / "cx.toml"
        if config.is_file():
            workspace = _toml(config).get("workspace", {})
            members = workspace.get("members", {}) if isinstance(workspace, dict) else {}
            if isinstance(members, dict):
                members = list(members.values())
            if isinstance(members, list) and any(_local(ancestor, p) == root for p in members):
                return ancestor
            break
    return root


def _graph(directory, workspace):
    """Resolve declared local path dependencies only, never run Lake or fetch."""
    packages = {}
    visiting = set()

    def visit(folder, requested=None):
        if (not folder.is_relative_to(workspace) or folder in visiting or
                folder in directory.parents or (folder / "lakefile.lean").exists()):
            raise ConfigError(f"unsupported Lake directory or dependency cycle: {folder.name}")
        data = _toml(folder / "lakefile.toml")
        name = data.get("name")
        if not isinstance(name, str) or not re.fullmatch(r"[A-Za-z_][A-Za-z_0-9.-]*", name):
            raise ConfigError("invalid Lake package name")
        if requested is not None and name != requested:
            raise ConfigError(f"Lake package name mismatch for {requested}")
        if not isinstance(data.get("version", "0.0.0"), str):
            raise ConfigError(f"invalid Lake package version in {name}")
        if name in packages:
            if packages[name]["root"] != folder:
                raise ConfigError(f"conflicting origins for Lake package {name}")
            return name
        libraries = data.get("lean_lib", [])
        if (not isinstance(libraries, list) or
                any(not isinstance(lib, dict) or lib.get("srcDir", ".") != "." for lib in libraries) or
                data.get("srcDir", ".") != "." or data.get("packagesDir", ".lake/packages") != ".lake/packages"):
            raise ConfigError(f"unsupported Lake directory override in {name}")
        edges = data.get("require", [])
        if not isinstance(edges, list):
            raise ConfigError("expected [[require]] entries")
        visiting.add(folder)
        children = []
        for edge in edges:
            if (not isinstance(edge, dict) or set(edge) != {"path", "name"} or
                    not isinstance(edge["name"], str) or edge["name"] in children):
                raise ConfigError("only unique local Lake [[require]] name/path entries are supported")
            children.append(visit(_local(folder, edge["path"], parent=True), edge["name"]))
        visiting.remove(folder)
        packages[name] = {"root": folder, "origin": folder.relative_to(workspace).as_posix(),
                          "version": data.get("version", "0.0.0"), "requires": children, "files": {}}
        return name

    top = visit(directory)
    files, folded, inputs = {}, set(), {}
    roots = {p["root"] for p in packages.values()}
    for name, pkg in packages.items():
        folder = pkg["root"]
        for config in ("lakefile.toml", "lean-toolchain", MANIFEST):
            path = folder / config
            if path.is_symlink():
                raise ConfigError(f"symlinked Lake input {config}")
            if path.exists():
                inputs[path.relative_to(workspace).as_posix()] = path
        for parent, dirs, names in os.walk(folder, onerror=_walk_error):
            parent = Path(parent)
            dirs[:] = [d for d in dirs if d not in HIDDEN and parent / d not in roots]
            if any(_linked(parent / d) for d in dirs):
                raise ConfigError(f"linked source directory in {name}")
            for leaf in names:
                if not leaf.endswith(".lean"):
                    continue
                path = parent / leaf
                key = path.relative_to(folder).as_posix()
                module = key[:-5].replace("/", ".")
                if (not NAME.fullmatch(module) or module.replace(".", "/") + ".lean" != key or
                        module.split(".")[0] in {"Lean", "Init", "Lake", "Std", "CXGenerated"} or
                        key.casefold() in folded or _linked(path) or not path.is_file() or
                        path.stat().st_nlink != 1):
                    raise ConfigError(f"invalid, linked, shadowed or duplicate Lean module: {key}")
                folded.add(key.casefold())
                files[key] = pkg["files"][key] = path
                inputs[path.relative_to(workspace).as_posix()] = path
        if not pkg["files"]:
            raise ConfigError(f"missing Lean sources for {name}")
    root = packages.pop(top)
    if not {"Spec.lean", "Proofs.lean"} <= root["files"].keys():
        raise ConfigError("the project must provide Spec.lean and Proofs.lean")
    return top, root, packages, files, inputs


def _walk_error(error):
    raise ConfigError(f"cannot enumerate Lean sources: {error}")


def _changes(workspace, record):
    changed = []
    for key, expected in record["inputs"].items():
        try:
            path = _local(workspace, key)
            if not path.is_file() or _digest(path) != expected:
                changed.append(key)
        except (ConfigError, OSError):
            changed.append(key)
    return changed


def load(root):
    root = Path(root).resolve(strict=True)
    cx = _toml(root / "cx.toml")
    package, formal = cx.get("package"), cx.get("formal")
    if not isinstance(package, dict) or not isinstance(package.get("name"), str) or not package["name"]:
        raise ConfigError("select a CX package")
    if not isinstance(formal, dict) or set(formal) - {"directory", "manifest"}:
        raise ConfigError("expected [formal] with optional directory and manifest")
    directory = _local(root, formal.get("directory", "formal"))
    manifest = _local(directory, formal.get("manifest", "obligations.toml"))
    workspace = _workspace(root)
    try:
        rows, policy = _obligations(manifest)
        top, package_info, deps, files, inputs = _graph(directory, workspace)
    except ConfigError as error:
        # Even when an entire dependency vanished, report all damaged
        # inputs of the last lock in a single offline diagnostic.
        if (directory / "formal.lock").is_file():
            record = _json(directory / "formal.lock")
            if isinstance(record.get("inputs"), dict):
                changed = _changes(workspace, record)
                if changed:
                    raise ConfigError(f"{error}; missing or changed: " + ", ".join(changed)) from error
        raise
    for path in (manifest, directory / "lean-toolchain", root / "cx.toml"):
        inputs[path.relative_to(workspace).as_posix()] = path
    return dict(name=package["name"], root=root, workspace=workspace, directory=directory,
                manifest=manifest, rows=rows, policy=policy, deps=deps, files=files, inputs=inputs,
                lockfile=directory / "formal.lock", lake_name=top, package=package_info)


def _registry(root):
    cache = root / ".cx/formal"
    if _linked(cache.parent) or _linked(cache) or cache.resolve() != cache:
        raise ConfigError("aliased .cx/formal directory")
    return cache


def _prefix(root, explicit, *, discover):
    chosen = explicit or os.environ.get("CX_LEAN_HOME")
    if chosen:
        return Path(chosen).resolve()
    local = _registry(root) / "toolchain.json"
    if local.exists():
        saved = _json(local).get("prefix")
        if not isinstance(saved, str) or not Path(saved).is_absolute():
            raise ConfigError("invalid CX Formal local toolchain path")
        return Path(saved).resolve()
    if discover:
        exe = shutil.which("lean")
        if exe:
            real = Path(exe).resolve()
            if real.name in ("lean", "lean.exe") and (real.parents[1] / "lib/lean/Init.olean").is_file():
                return real.parents[1]
    return None


def _host(prefix, expected=None):
    if not prefix:
        raise ConfigError("missing Lean toolchain; supply --toolchain or CX_LEAN_HOME")
    suffix = ".exe" if os.name == "nt" else ""
    lean, lake = (prefix / "bin" / (name + suffix) for name in ("lean", "lake"))
    env = prefix / "lib/lean"
    missing = [str(path) for path in (lean, lake, env / "Init.olean")
               if not path.is_file() or not path.resolve().is_relative_to(prefix)]
    missing += [str(p) for p in (lean, lake) if p.is_file() and not os.access(p, os.X_OK)]
    if missing:
        raise ConfigError("missing toolchain files: " + ", ".join(missing))
    if lean.samefile(lake) or lean.is_symlink() or lake.is_symlink():
        raise ConfigError("use an installed Lean prefix, not elan proxies")
    # Never invoke an unverified executable during restore. Version output
    # belongs to the exact binaries fingerprinted at explicit lock time.
    if expected is None:
        outputs = []
        for exe in (lean, lake):
            try:
                result = subprocess.run([exe, "--version"], cwd=prefix, capture_output=True,
                                        text=True, timeout=15, check=True)
            except (OSError, subprocess.SubprocessError) as error:
                raise ConfigError(f"cannot identify {exe.name}: {error}") from error
            outputs.append(result.stdout.strip())
        version = re.search(r"^Lean \(version (" + VERSION + r")[,)]", outputs[0])
        if (not version or not outputs[1].startswith("Lake version ") or
                f"(Lean version {version[1]})" not in outputs[1]):
            raise ConfigError("Lean/Lake version mismatch")
        details = dict(version=version[1], leanVersion=outputs[0], lakeVersion=outputs[1])
    else:
        details = {k: expected.get(k) for k in ("version", "leanVersion", "lakeVersion")}
    # Include the kernel's shared library and all imported object files.
    paths = [lean, lake, *prefix.joinpath("bin").glob("*.dll")]
    paths.extend(p for p in env.rglob("*") if p.is_file() and
                 (".olean" in p.name or p.suffix in {".so", ".dylib", ".dll"}))
    hashes = {}
    for p in paths:
        if not p.resolve().is_relative_to(prefix):
            raise ConfigError(f"toolchain input outside installation: {p.name}")
        hashes[p.relative_to(prefix).as_posix()] = _digest(p)
    details.update(source="local-install", host=platform.system() + "-" + platform.machine(),
                   leanSha256=hashes["bin/" + lean.name], lakeSha256=hashes["bin/" + lake.name],
                   environmentSha256=_hash(hashes))
    return details, lean, lake


def _lake(p):
    rows = []
    for name, dep in p["deps"].items():
        folder = Path(os.path.relpath(dep["root"], p["directory"])).as_posix()
        rows.append(dict(name=name, type="path", dir=folder, scope="",
                         inherited=name not in p["package"]["requires"],
                         configFile="lakefile.toml", manifestFile=MANIFEST))
    return dict(version="1.1.0", name=p["lake_name"], lakeDir=".lake",
                packagesDir=".lake/packages", packages=rows)


def _snapshot(p, host, lake):
    requested = _read(p["directory"] / "lean-toolchain").strip()
    if not re.fullmatch(r"(?:leanprover/lean4:)?v?" + VERSION, requested):
        raise ConfigError("lean-toolchain must pin a Lean 4 release")
    if host and requested.split(":")[-1].removeprefix("v") != host.get("version"):
        raise ConfigError("locked lean-toolchain does not match installed Lean version")
    protected = {}
    for key, path in p["inputs"].items():
        if path in (p["root"] / "cx.toml", p["directory"] / "Proofs.lean",
                    p["directory"] / MANIFEST):
            continue
        if path.name == "lean-toolchain" and _read(path).strip() != requested:
            raise ConfigError(f"incompatible Lean version in {key}")
        protected[key] = _digest(path)
    protected[(p["directory"] / MANIFEST).relative_to(p["workspace"]).as_posix()] = hashlib.sha256(lake).hexdigest()
    deps = {}
    for name, dep in p["deps"].items():
        files = {key: protected[path.relative_to(p["workspace"]).as_posix()]
                 for key, path in dep["files"].items()}
        deps[name] = dict(origin=dep["origin"], version=dep["version"], requires=dep["requires"],
                          sourceSha256=_hash(files))
    return dict(format="cx-formal-lock/1", adapter=1, package=p["name"], leanToolchain=requested,
                status="locked" if host else "pending", toolchain=host, dependencies=deps,
                policyDigest=_hash(p["policy"]), inputs=protected)


def _write(path, data):
    """Replace one complete file. Never write through a symlink."""
    if path.resolve() != path:
        raise ConfigError(f"aliased output {path.name}")
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.is_file() and path.read_bytes() == data:
        return False
    temp = tempfile.NamedTemporaryFile(dir=path.parent, prefix=".cx-", delete=False)
    name = Path(temp.name)
    try:
        with temp:
            temp.write(data)
            temp.flush()
            os.fsync(temp.fileno())
        if path.is_file():
            name.chmod(path.stat().st_mode & 0o777)
        os.replace(name, path)
    finally:
        name.unlink(missing_ok=True)
    return True


@contextmanager
def _writer(root):
    cache = _registry(root)
    cache.mkdir(parents=True, exist_ok=True)
    marker = cache / "project.lck"
    if marker.is_symlink():
        raise ConfigError("aliased writer lock")
    with marker.open("a+b") as guard:
        if os.name == "nt":
            import msvcrt
            if not guard.tell():
                guard.write(b"\0")
                guard.flush()
            guard.seek(0)
            msvcrt.locking(guard.fileno(), msvcrt.LK_LOCK, 1)
        else:
            import fcntl
            fcntl.flock(guard.fileno(), fcntl.LOCK_EX)
        yield


def _rollback(originals):
    for path, old in reversed(originals.items()):
        if old is None:
            path.unlink(missing_ok=True)
        else:
            _write(path, old)


def _publish(updates):
    originals = {}
    try:
        for path, data in updates.items():
            if path.resolve() != path:
                raise ConfigError(f"aliased output {path.name}")
            old = path.read_bytes() if path.is_file() else None
            if _write(path, data):
                originals[path] = old
    except BaseException:
        _rollback(originals)
        raise
    return originals


def _save(p, prefix, host):
    lake = _encode(_lake(p))
    record = _snapshot(p, host, lake)
    updates = {p["directory"] / MANIFEST: lake}
    if prefix:
        updates[_registry(p["root"]) / "toolchain.json"] = _encode(dict(prefix=str(prefix)))
    updates[p["lockfile"]] = _encode(record)
    changed = _publish(updates)
    return dict(status=record["status"], package=p["name"], changed=bool(changed),
                toolchainDigest=_hash(host) if host else None, policyDigest=record["policyDigest"],
                dependencies=record["dependencies"])


def lock(project, toolchain=None):
    root = project["root"]
    with _writer(root):
        prefix = _prefix(root, toolchain, discover=True)
        host, _, _ = _host(prefix)
        p = load(root)
        result = _save(p, prefix, host)
        project.update(load(root))
        return result


def restore(project, toolchain=None):
    p = load(project["root"])
    record = _json(p["lockfile"])
    if record.get("format") != "cx-formal-lock/1" or not isinstance(record.get("inputs"), dict):
        raise ConfigError("invalid formal.lock")
    if record.get("status") != "locked" or not isinstance(record.get("toolchain"), dict):
        raise ConfigError("pending Lean toolchain; run cx formal lock")
    prefix = _prefix(p["root"], toolchain, discover=False)
    problems = []
    try:
        host, lean, lake = _host(prefix, record["toolchain"])
        if host != record["toolchain"]:
            problems.append("toolchain identity")
    except ConfigError as error:
        problems.append(str(error))
    problems.extend(_changes(p["workspace"], record))
    if problems:
        raise ConfigError("missing or changed locked inputs: " + ", ".join(problems))
    manifest = p["directory"] / MANIFEST
    if _json(manifest) != _lake(p) or record != _snapshot(p, host, manifest.read_bytes()):
        raise ConfigError("formal.lock differs from current sources, policy or dependencies")
    for module in p["files"]:
        if (prefix / "lib/lean" / Path(module).with_suffix(".olean")).exists():
            raise ConfigError(f"module shadows a toolchain module: {module}")
    fingerprint = _hash({"lock": record, "proof": _digest(p["files"]["Proofs.lean"])})
    p.update(toolchain=prefix, lean=lean, lake=lake, lock=record, toolchainDigest=_hash(host),
             policyDigest=record["policyDigest"], inputDigest=fingerprint)
    project.update(p)
    return dict(status="restored", package=p["name"], toolchainDigest=p["toolchainDigest"],
                policyDigest=p["policyDigest"], inputDigest=fingerprint, dependencies=record["dependencies"])


def init(root, dry_run=False, directory=None, toolchain=None):
    root = Path(root).resolve(strict=True)
    if not dry_run:
        with _writer(root):
            return _init(root, False, directory, toolchain)
    return _init(root, True, directory, toolchain)


def _init(root, dry_run, directory, toolchain):
    config = root / "cx.toml"
    config_text = _read(config) if config.exists() or config.is_symlink() else ""
    data = _toml(config) if config_text else {}
    if data and not isinstance(data.get("package"), dict):
        raise ConfigError("select a CX package before formal init")
    name = data.get("package", {}).get("name", root.name)
    if not isinstance(name, str) or not re.fullmatch("[a-z][a-zA-Z0-9_-]{0,62}", name):
        if config_text:
            raise ConfigError("invalid CX package name")
        name = "formal_demo"
    formal = data.get("formal", {})
    if not isinstance(formal, dict) or set(formal) - {"directory", "manifest"}:
        raise ConfigError("invalid [formal] table")
    folder = formal.get("directory", "formal")
    if directory is not None:
        if "formal" in data and folder != directory:
            raise ConfigError("existing [formal] directory differs from --directory")
        folder = directory
    path = _local(root, folder)
    manifest = _local(path, formal.get("manifest", "obligations.toml"))
    lockfile = path / "formal.lock"
    if lockfile.exists() or lockfile.is_symlink():
        if "formal" not in data:
            raise ConfigError("unmanaged formal.lock already exists")
        load(root)
        record = _json(lockfile)
        status = record.get("status")
        if record.get("format") != "cx-formal-lock/1" or status not in ("pending", "locked"):
            raise ConfigError("invalid existing formal.lock")
        return dict(package=name, status=status, changed=False, dryRun=dry_run, files=[])
    if path.exists() and not path.is_dir():
        raise ConfigError("formal directory is not a directory")
    if directory is None and "formal" not in data and path.is_dir() and any(path.iterdir()):
        raise ConfigError("use --directory to adopt an existing Lake directory")
    if (path / "lakefile.lean").exists():
        raise ConfigError("only declarative lakefile.toml projects are supported")
    updates = {}
    if "formal" not in data:
        begin = config_text or "[package]\nname = " + json.dumps(name) + "\n"
        updates[config] = (begin.rstrip("\n") + "\n\n[formal]\ndirectory = " +
                           json.dumps(folder, ensure_ascii=False) + '\nmanifest = "obligations.toml"\n').encode()
    for key, source in SCAFFOLD.items():
        output = manifest if key == "obligations.toml" else path / key
        if output.exists() or output.is_symlink():
            if _read(output) != source:
                raise ConfigError(f"existing file conflicts with scaffold: {key}")
        else:
            updates[output] = source.encode()
    lakefile = path / "lakefile.toml"
    if lakefile.exists():
        _toml(lakefile)
    else:
        updates[lakefile] = (f'name = "{name}"\nversion = "0.1.0"\n'
                             'defaultTargets = ["Proofs"]\n\n[[lean_lib]]\nname = "Spec"\n'
                             '\n[[lean_lib]]\nname = "Proofs"\n').encode()
    prefix = _prefix(root, toolchain, discover=True)
    host = _host(prefix)[0] if prefix else None
    tag = path / "lean-toolchain"
    if not tag.exists():
        version = host["version"] if host else "4.19.0"
        updates[tag] = f"leanprover/lean4:v{version}\n".encode()
    elif host and _read(tag).strip().split(":")[-1].removeprefix("v") != host["version"]:
        raise ConfigError("existing lean-toolchain differs from selected Lean")
    changed = [p.relative_to(root).as_posix() for p in (*updates, path / MANIFEST, lockfile)]
    result = dict(package=name, status="locked" if host else "pending", changed=True,
                  dryRun=dry_run, files=changed)
    if not dry_run:
        originals = _publish(updates)
        try:
            project = load(root)
            if (path / MANIFEST).exists() and _json(path / MANIFEST) != _lake(project):
                raise ConfigError("existing Lake manifest conflicts with local dependencies")
            _save(project, prefix, host)
        except BaseException:
            _rollback(originals)
            raise
    return result
