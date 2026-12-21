# SPDX-License-Identifier: Apache-2.0
"""Identity, compilation receipts and checked source storage for CX Formal."""
from contextlib import contextmanager
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import tempfile
import tomllib

from project import ConfigError
import runner


def digest(data):
    if isinstance(data, Path):
        with data.open("rb") as stream:
            import hashlib
            return hashlib.file_digest(stream, "sha256").hexdigest()
    return sha256(data).hexdigest()


def key(tag, **fields):
    h = sha256()
    for k, v in sorted(dict(fields, format="cx-formal-" + tag + "/1").items()):
        for part in (k.encode(), json.dumps(v, sort_keys=True, ensure_ascii=False,
                                          separators=(",", ":"), allow_nan=False).encode()):
            h.update(len(part).to_bytes(8, "big"))
            h.update(part)
    return h.hexdigest()


def write(path, data):
    if not isinstance(data, bytes):
        data = (json.dumps(data, ensure_ascii=False, sort_keys=True, indent=2) + "\n").encode()
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as f:
        temp = Path(f.name)
        f.write(data)
    try:
        temp.replace(path)
    finally:
        temp.unlink(missing_ok=True)


def inside(root, name, directory=False):
    if not isinstance(name, str) or not name or Path(name).is_absolute():
        raise ConfigError(f"expected a package-relative path: {name}")
    p = root / name
    if ".." in Path(name).parts or p.resolve() != p or not (
            p.is_dir() if directory else p.is_file()):
        raise ConfigError(f"missing, linked or external input: {name}")
    return p


def store(root):
    path = root / ".cx" / "formal"
    if path.resolve() != path:
        raise ConfigError("linked formal cache")
    return path


@contextmanager
def locked(path):
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.resolve() != path:
        raise ConfigError("linked cache lock")
    with path.open("a+b") as f:
        if os.name == "nt":
            import msvcrt
            if not f.tell():
                f.write(b"\0")
                f.flush()
            f.seek(0)
            msvcrt.locking(f.fileno(), msvcrt.LK_LOCK, 1)
        else:
            import fcntl
            fcntl.flock(f.fileno(), fcntl.LOCK_EX)
        yield


def adapter():
    home = Path(__file__).resolve().parent
    return {p.name: digest(p) for p in home.iterdir() if p.suffix in {".py", ".lean"}}


def inputs(p):
    return {**{name: digest(path) for name, path in p["inputs"].items()},
            "$lock": digest(p["lockfile"])}


def stage_sources(p, stage, fresh, readonly):
    # Only source blobs are cached. No .olean or previous verdict is trusted.
    blobs = store(p["root"]) / "sources"
    if blobs.resolve() != blobs:
        raise ConfigError("linked source store")
    hits = 0
    for name, path in p["files"].items():
        target = stage / name
        if not target.resolve().is_relative_to(stage):
            raise ConfigError("invalid stage path")
        expected = p["fingerprints"][path.relative_to(p["workspace"]).as_posix()]
        blob = blobs / expected
        if not fresh and not blob.is_symlink() and blob.is_file() and blob.stat().st_size == path.stat().st_size:
            data = blob.read_bytes()
            if digest(data) == expected:
                hits += 1
                write(target, data)
                continue
        data = path.read_bytes()
        if digest(data) != expected:
            raise ConfigError(f"source changed: {name}")
        if not readonly:
            with locked(blobs / (expected + ".lock")):
                write(blob, data)
        write(target, data)
    return hits


def compiler(explicit):
    if explicit:
        exe = Path(explicit).resolve()
    else:
        exe = Path(__file__).resolve().parents[2] / "lib/cxc/bin" / ("cxc.exe" if os.name == "nt" else "cxc")
    if not exe.is_file():
        raise ConfigError("a hosted CXC is required for this binding; pass --cxc PATH")
    return exe.resolve()


def binding(p, row, args, work):
    """Resolve one reviewed translation unit, not the whole application."""
    b, root = row["binding"], p["root"]
    if set(b) - {"target", "source", "symbol", "spec", "defines", "includes", "cpp2", "candidate"}:
        raise ConfigError("unknown binding input")
    source = inside(root, b.get("source"))
    if source.suffix not in {".cpp", ".cc", ".cxx"}:
        raise ConfigError("bind a C++ translation unit")
    config = tomllib.loads((root / "cx.toml").read_text(encoding="utf-8"))
    item = b.get("target")
    if not isinstance(item, str) or (item != p["name"] and item not in config.get("target", {})):
        raise ConfigError("binding.target must name this package or a declared target")
    symbol = b.get("symbol")
    if not isinstance(symbol, str) or not re.fullmatch(r"[\w:<> ,*&]+\([^()\n]*\)(?: const)?", symbol):
        raise ConfigError("binding.symbol requires a fully specified function signature")
    cxc = compiler(args.cxc)
    work.mkdir(parents=True, exist_ok=True)

    def invoke(*flags):
        run = runner.run([cxc, *flags], cwd=root, timeout=p["policy"]["timeout_seconds"])
        if run.returncode:
            raise ValueError("CXC: " + run.stderr.replace(str(root), ".")[:1500])
        return run.stdout.strip()

    driver = json.loads(invoke("--version", "--json"))
    if driver.get("schema") != "cxc.driver.v1" or driver.get("backend") != "gcc":
        raise ConfigError("expected the hosted CXC driver")
    triple = invoke("-dumpmachine")
    if args.target and args.target != triple:
        raise ValueError("only the matching hosted CXC target is supported")
    flags = ["-std=c++23", "-O2" if args.profile == "release" else "-O0"]
    defines = b.get("defines", [])
    includes = b.get("includes", [])
    if not isinstance(defines, list) or not isinstance(includes, list):
        raise ConfigError("binding defines and includes must be lists")
    for macro in defines + args.define:
        if not isinstance(macro, str) or not re.fullmatch(r"[A-Za-z_]\w*(?:=[-A-Za-z0-9_+.]+)?", macro):
            raise ConfigError("invalid macro")
        flags.append("-D" + macro)
    for folder in includes:
        flags += ["-I", inside(root, folder, True).relative_to(root).as_posix()]
    tree, deps, pp = work / "original.txt", work / "inputs.d", work / "unit.ii"
    src = "./" + source.relative_to(root).as_posix()
    invoke(*flags, "-E", "-P", "-MD", "-MF", deps, "-MT", "unit", src, "-o", pp)
    invoke(*flags, "-fdump-tree-original=" + str(tree), "-fsyntax-only", src)
    functions = re.findall(r"^;; Function (.+?) \(null\)$", tree.read_text(encoding="utf-8"), re.M)
    def normal(s):
        return re.sub(r"\s+", "", s)
    matches = [f for f in functions if normal(f).endswith(normal(symbol)) and
               re.search(r"(?:^|\s)" + re.escape(symbol.split("(")[0].strip()) + r"\s*\(", f)]
    if len(matches) != 1:
        raise ValueError(f"expected one definition of {symbol}, found {len(matches)}")
    data = deps.read_text(encoding="utf-8").replace("\\\n", " ").removeprefix("unit:")
    files = {}
    for dep in re.findall(r"(?:\\[ #]|[^\s])+", data):
        name = dep.replace("\\ ", " ").replace("\\#", "#").replace("$$", "$")
        path = (root / name).resolve(strict=True)
        label = path.relative_to(root).as_posix() if path.is_relative_to(root) else path.as_posix()
        files[label] = digest(path)
    for folder in {root, p["workspace"]}:
        for name in ("cx.toml", "cx.lock"):
            path = folder / name
            if path.exists():
                files[path.relative_to(p["workspace"]).as_posix() + "@workspace"] = digest(path)
    if "cpp2" in b:
        origin = b["cpp2"]
        if not isinstance(origin, dict) or set(origin) != {"source", "dialect", "transpiler", "headers", "line_map"}:
            raise ConfigError("incomplete Cpp2 provenance")
        if not isinstance(origin["headers"], list) or not origin["headers"] or not origin["dialect"]:
            raise ConfigError("Cpp2 requires pinned headers and dialect")
        for name in [origin["source"], origin["transpiler"], origin["line_map"], *origin["headers"]]:
            files[name] = digest(inside(root, name))
    identity = dict(compiler=digest(cxc), triple=triple, flags=flags,
                    version=driver["gnuDriver"], profile=args.profile)
    sdk = cxc.parent.parent
    metadata = sdk / "share/cxc/sdk.json"
    if not metadata.is_file():
        raise ValueError("CXC SDK inventory not found")
    frontend = json.loads(metadata.read_bytes())["frontend"]
    identity.update(inventory=digest(metadata), frontend=digest(inside(sdk, frontend)))
    instance = item + "/" + triple + "/" + args.profile + "/" + key("instance", **identity)[:16]
    receipt = dict(declaration=matches[0], binding=b, inputs=files, preprocessed=digest(pp),
                   target=identity, instance=instance)
    return dict(receipt, digest=key("binding", **receipt), functions=functions)
