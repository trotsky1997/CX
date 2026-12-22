"""Validate the two CX workspace generations before packaging any binaries."""
import argparse
import hashlib
import json
import os
import re
import runpy
from pathlib import Path, PurePosixPath
import tomllib

SOURCE = Path(__file__).resolve().parents[1]
LIBRARIES = {"cxabi": "libcxabi.a", "cxrt": "libcxrt.a"}
TOOLS = {"cx": "cx", "worker": "cx-clang-worker", "launcher": "cx-launcher", **LIBRARIES}
FLAGS = ["-std=c++29", "-fmodules", "-freflection", "-fcontracts",
         "-fcontract-evaluation-semantic=enforce", "-fpattern-matching"]


def source_fingerprint(root, project):
    groups = (["cx.toml", "src", "packages", "schema", "support", "third_party/include"]
              if project == "cx" else
              ["cx.toml", "sdk/packages", "sdk/runtime", "sdk/libstdcxx/cxlib", "sdk/frontends/cpp2", "dev/src",
               "dev/cppgm.cpp", "dev/cxc.cpp", "dev/cxc.manifest", "dev/cxc_platform.h"])
    files = {}
    for name in groups:
        source = root / name
        for p in sorted(source.rglob("*")) if source.is_dir() else [source]:
            rel = p.relative_to(root)
            if any(x in rel.parts for x in (".cx", "__pycache__", "gcm.cache", ".git")):
                continue
            if project == "cxc" and p.is_symlink():
                raise ValueError("linked source input " + str(rel))
            if p.is_dir():
                continue
            if name not in ("sdk/libstdcxx/cxlib", "sdk/frontends/cpp2") and p.suffix not in {".cpp", ".cc", ".h", ".hpp", ".in", ".inc", ".ipp", ".manifest", ".def",
                                ".tpp", ".cppm", ".toml", ".json", ".c", ".ixx"}:
                continue
            if not p.is_file() or p.is_symlink():
                raise ValueError("invalid source input " + str(rel))
            with p.open("rb") as stream:
                files[rel.as_posix()] = hashlib.file_digest(stream, "sha256").hexdigest()
    return hashlib.sha256(json.dumps(files, sort_keys=True, separators=(",", ":")).encode()).hexdigest()


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def require(valid, reason):
    if not valid:
        raise ValueError("self-host: " + reason)


def windows_drive_roots(values):
    """Validate explicit local roots without inventing a WSL mount convention."""
    if values is None:
        return None
    require(isinstance(values, dict), "Windows drive mappings must be a dictionary")
    roots = {}
    for drive, value in values.items():
        require(isinstance(drive, str) and re.fullmatch("[A-Za-z]", drive),
                "Windows drive mapping needs a single drive letter")
        drive = drive.upper()
        require(drive not in roots, "duplicate Windows drive mapping " + drive)
        require(isinstance(value, (str, os.PathLike)), "invalid Windows drive root " + drive)
        root = Path(value)
        require(root.is_absolute() and root.is_dir() and not root.is_symlink()
                and root.resolve(strict=True) == root, "missing or indirect Windows drive root " + drive)
        roots[drive] = root
    return roots


def parse_windows_drives(values):
    if values is None:
        return None
    roots = {}
    for value in values:
        require(isinstance(value, str) and re.fullmatch(r"[A-Za-z]=.+", value),
                "expected --windows-drive DRIVE=ABSOLUTE_ROOT")
        drive, root = value.split("=", 1)
        drive = drive.upper()
        require(drive not in roots, "duplicate Windows drive mapping " + drive)
        roots[drive] = Path(root)
    return windows_drive_roots(roots)


class EvidencePaths:
    """Resolve receipt and command paths through one live-file policy."""

    def __init__(self, windows_drives=None):
        self.drives = windows_drive_roots(windows_drives)

    def absolute(self, value):
        require(isinstance(value, str) and value and not any(c in value for c in "\0\r\n"),
                "invalid Cpp2 evidence path")
        require(not value.startswith(("\\\\", "//")), "UNC Cpp2 evidence is unsupported")
        if re.match("^[A-Za-z]:", value):
            require(len(value) > 2 and value[2] in "\\/", "drive-relative Cpp2 evidence is unsupported")
            return True
        require(not value.startswith("\\"), "root-relative Windows evidence is unsupported")
        return Path(value).is_absolute()

    def path(self, value, *, directory=None, kind="file", allow_missing=False):
        absolute = self.absolute(value)
        mapped = re.match("^([A-Za-z]):[\\\\/]", value)
        boundary = None
        if mapped and (os.name != "nt" or self.drives is not None):
            drive = mapped[1].upper()
            require(self.drives is not None and drive in self.drives,
                    "Windows drive " + drive + " needs an explicit mapping")
            boundary = self.drives[drive]
            parts = re.split(r"[\\/]", value[3:]) if value[3:] else []
            require(all(p and p not in (".", "..") and not p.endswith((".", " "))
                        and not any(c in p for c in '<>:"|?*') for p in parts),
                    "noncanonical Windows evidence path")
            path = boundary.joinpath(*parts)
        else:
            path = Path(value)
            if not absolute:
                require(directory is not None, "Cpp2 evidence path must be absolute")
                if self.drives is not None:
                    parts = re.split(r"[\\/]", value)
                    require(all(p and p not in (".", "..") and not p.endswith((".", " "))
                                and not any(c in p for c in '<>:"|?*') for p in parts),
                            "noncanonical Windows argument path")
                    path = Path(*parts)
                path = directory / path
        require(path.is_absolute() and (boundary is None or path.is_relative_to(boundary)),
                "Cpp2 evidence escaped its drive mapping")
        if kind == "directory":
            require(path.is_dir(), "missing Cpp2 evidence directory")
        elif kind == "file":
            require(path.is_file(), "missing Cpp2 evidence file")
        elif kind == "output":
            require(not path.exists() or path.is_file(), "Cpp2 output is not a regular file")
        elif not allow_missing:
            require(path.exists(), "missing Cpp2 command input")
        require(not path.is_symlink() and path.resolve(strict=not allow_missing) == path
                and (not allow_missing or path.parent.is_dir()), "indirect or noncanonical Cpp2 evidence path")
        return path


def check_files(root, entries):
    root = root.resolve(strict=True)
    for name, expected in entries.items():
        part = root / name
        require(part.is_file() and not part.is_symlink() and part.resolve().is_relative_to(root)
                and part.relative_to(root).as_posix() == name and digest(part) == expected,
                "changed input " + name)


def cpp2_file(root, name):
    require(isinstance(name, str), "invalid Cpp2 path")
    part = PurePosixPath(name)
    require(isinstance(name, str) and name and part.as_posix() == name and not part.is_absolute()
            and ".." not in part.parts and not any(c in name for c in "\\:\0\r\n"), "invalid Cpp2 path")
    path = root / name
    require(path.is_file() and not path.is_symlink() and path.resolve(strict=True) == path,
            "missing or indirect Cpp2 input " + name)
    return path


def verify_cpp2_source(root, component):
    """Bind every source extension and support file to the installed component."""
    base = root.resolve(strict=True) / "sdk/frontends/cpp2"
    source = cpp2_file(base, "source.json")
    require(digest(source) == component["sourceSha256"], "Cpp2 source inventory changed")
    data = json.loads(source.read_bytes())
    require(isinstance(data, dict) and data["schema"] == "cxc.cpp2.source.v1" and data["language"] == component["language"]
            and data["revision"] == component["revision"] and isinstance(data["files"], dict),
            "wrong Cpp2 source inventory")
    actual = set()
    for path in base.rglob("*"):
        require(not path.is_symlink(), "linked Cpp2 source")
        if path.is_file():
            actual.add(path.relative_to(base).as_posix())
    require(actual == {*data["files"], "source.json"}, "Cpp2 source file set changed")
    for name, expected in data["files"].items():
        require(digest(cpp2_file(base, name)) == expected, "Cpp2 source changed: " + name)
    for name, expected in component["files"].items():
        if name.startswith("include/cxc/cpp2/"):
            origin = "include/" + name.removeprefix("include/cxc/cpp2/")
        elif name == "share/cxc/licenses/cppfront-LICENSE":
            origin = "LICENSE"
        else:
            continue
        require(data["files"].get(origin) == expected, "Cpp2 installed source differs: " + name)
    recipe = cpp2_file(root.resolve(strict=True), "sdk/packages/cpp2/cx.toml")
    require(digest(recipe) == component["build"]["recipeSha256"], "Cpp2 target recipe changed")
    return data


def verify_cpp2_component(sdk, index, platform, compiler_source=None, *, allow_missing=False):
    api = runpy.run_path(str(Path(__file__).with_name("cxc_cpp2.py")))
    sdk = sdk.resolve(strict=True)
    present = any((sdk / n).exists() or (sdk / n).is_symlink() or n in index["files"]
                  for n in api["required"](platform))
    if allow_missing and not present:
        return None
    api["inspect"](sdk, platform, index)
    component = json.loads((sdk / api["MANIFEST"]).read_bytes())
    require(set(component["files"]) == api["required"](platform) - {api["MANIFEST"]},
            "unexpected Cpp2 component files")
    recipe = component.get("build", {})
    require(isinstance(recipe, dict) and set(recipe) == {"schema", "sourceSha256", "recipeSha256", "flags"}
            and recipe["schema"] == "cxc.cpp2.recipe.v1" and recipe["flags"] == FLAGS
            and recipe["sourceSha256"] == component.get("sourceSha256")
            and all(isinstance(recipe.get(k), str) and re.fullmatch("[0-9a-f]{64}", recipe[k])
                    for k in ("sourceSha256", "recipeSha256")), "noncanonical Cpp2 build recipe")
    if compiler_source:
        verify_cpp2_source(compiler_source, component)
    return component


def verify_cpp2_receipt(receipt, sdk, index, platform, build, compiler_source=None, *, windows_drives=None):
    """Recheck live build evidence; JSON hashes alone are not a build receipt."""
    resolver = EvidencePaths(windows_drives)
    component = verify_cpp2_component(sdk, index, platform, compiler_source)
    require(isinstance(receipt, dict) and receipt.get("schema") == "cxc.cpp2.build-receipt.v1" and receipt.get("mode") == "cx-workspace"
            and receipt.get("recipe") == component["build"], "wrong Cpp2 receipt recipe")
    tools = receipt.get("tools", {})
    require(isinstance(tools, dict) and set(tools) == {"cx", "compiler", "frontend"}, "missing Cpp2 producer evidence")
    paths = {}
    for name, item in {**tools, **{n: receipt[n] for n in ("source", "object", "product")}}.items():
        require(isinstance(item, dict) and set(item) == {"path", "sha256"}
                and isinstance(item["path"], str) and isinstance(item["sha256"], str),
                "invalid Cpp2 evidence " + name)
        path = resolver.path(item["path"])
        require(digest(path) == item["sha256"],
                "changed Cpp2 evidence " + name)
        paths[name] = path
    require(all(tools[n]["sha256"] == build[k] for n, k in
                (("cx", "cx"), ("compiler", "producer"), ("frontend", "frontend"))),
            "Cpp2 receipt used another producer")
    exe = "cppfront" + (".exe" if platform == "windows" else "")
    require(receipt["product"]["sha256"] == build["products"][exe]
            == component["files"][component["executable"]], "Cpp2 product and SDK differ")
    label = "sdk/frontends/cpp2/source/cppfront.cpp"
    units = [u for u in build["objects"] if u["name"] == "cxc-cpp2/" + label]
    require(len(units) == 1 and units[0]["source"] == label
            and units[0]["sourceSha256"] == receipt["source"]["sha256"]
            and units[0]["sha256"] == receipt["object"]["sha256"], "Cpp2 target object is unbound")
    require(len(paths["source"].parents) > 4, "invalid Cpp2 source location")
    workspace = paths["source"].parents[4]
    require(paths["source"] == workspace / label and paths["object"].is_relative_to(workspace)
            and paths["product"].is_relative_to(workspace), "Cpp2 build escaped its workspace")
    sources = verify_cpp2_source(workspace, component)
    require(sources["files"].get("source/cppfront.cpp") == receipt["source"]["sha256"],
            "Cpp2 compiled source differs")
    directory = resolver.path(receipt["directory"], kind="directory")
    require(directory.is_relative_to(workspace), "invalid Cpp2 working directory")
    commands = receipt["commands"]
    invocation, compile_args, link = (commands[n] for n in ("invocation", "compile", "link"))
    require(all(isinstance(args, list) and args and all(isinstance(a, str) and a for a in args)
                for args in (invocation, compile_args, link)), "invalid Cpp2 command evidence")
    require(invocation == build["command"] and resolver.path(invocation[0]).samefile(paths["cx"])
            and "build" in invocation and "--offline" in invocation and "--rebuild" in invocation,
            "Cpp2 receipt has another CX invocation")
    require(resolver.path(compile_args[0]).samefile(paths["compiler"]) and resolver.path(link[0]).samefile(paths["compiler"])
            and all(f in compile_args for f in FLAGS) and [a for a in compile_args if a.startswith("-std=")] == [FLAGS[0]]
            and "-O2" in compile_args and "-c" in compile_args, "wrong Cpp2 compilation profile")
    require("-o" in link and link.index("-o") + 1 < len(link), "Cpp2 link has no product path")
    # Normalize every operand before matching, so a valid first input cannot
    # short-circuit an unknown drive or indirect later path. Relative option
    # values such as '-x c++' need not name files; live evidence fields do.
    def operands(args, output=None):
        result = {}
        for i, name in enumerate(args[1:], 1):
            if not name.startswith("-"):
                absolute = resolver.absolute(name)
                result[i] = resolver.path(name, directory=directory,
                                          kind="output" if i == output else "candidate",
                                          allow_missing=(i == output or not absolute))
        return result
    for name in invocation[1:]:
        if not name.startswith("-") and resolver.absolute(name):
            resolver.path(name, kind="candidate")
    compile_paths = operands(compile_args)
    link_paths = operands(link, link.index("-o") + 1)
    require("-o" in compile_args and compile_args.index("-o") + 1 < len(compile_args)
            and compile_paths.get(compile_args.index("-o") + 1) is not None
            and compile_paths[compile_args.index("-o") + 1].samefile(paths["object"])
            and any(path.is_file() and path.samefile(paths["source"]) for path in compile_paths.values()),
            "Cpp2 command does not compile the recorded source and object")
    require(any(resolver.absolute(link[i]) and path.is_file() and path.samefile(paths["object"])
                for i, path in link_paths.items()),
            "Cpp2 command does not link the recorded object")
    output = link_paths.get(link.index("-o") + 1)
    require(output in (paths["product"], Path(str(paths["product"]) + ".pending")),
            "Cpp2 command links another product")
    return {"manifestSha256": digest(sdk / "share/cxc/cpp2.json"),
            "productSha256": receipt["product"]["sha256"], "language": component["language"],
            "revision": component["revision"]}


def verify_library(sdk, manifest, compiler_source):
    lib = json.loads((sdk / manifest).read_bytes())
    inc = "include/c++/17.0.0/"
    required = {inc + name for name in ("bits/std.cc", "hive", "linalg", "bits/cxc/execution_config.h")}
    require(lib["schema"] == "cxc.library.v1" and required.issubset(lib["files"])
            and "share/cxc/licenses/sources.json" in lib["files"], "incomplete CXC library inventory")
    check_files(sdk, lib["files"])
    if compiler_source:
        source = compiler_source / "sdk"
        needed = {p.relative_to(source).as_posix()
                  for p in (source / "libstdcxx").rglob("*") if p.is_file()}
        require(needed and set(lib["sources"]) == needed | {"install_support.py", "vendor/sources.json"},
                "CXC library source set changed")
        check_files(source, lib["sources"])
        for item in json.loads((source / "vendor/sources.json").read_bytes()):
            package = item["project"]
            base = source / "vendor" / package
            require(Path(package).name == package and not base.is_symlink() and base.is_dir()
                    and base.resolve().is_relative_to(source.resolve()), "invalid vendor " + package)
            checksum = hashlib.sha256()
            for p in sorted(base.rglob("*"), key=lambda f: f.as_posix()):
                require(not p.is_symlink(), "indirect vendor input " + str(p))
                if p.is_file():
                    checksum.update(p.relative_to(base).as_posix().encode() + b"\0")
                    checksum.update(bytes.fromhex(digest(p)))
            require(checksum.hexdigest() == item["treeSha256"], "changed vendor source " + package)


def verify_hosted(sdk, index, platform, compiler_source=None, *, allow_missing_cpp2=False):
    """Compare the installed compiler with both generations and the declared patch set."""
    win = platform == "windows"
    triple = "x86_64-w64-mingw32" if win else "x86_64-pc-linux-gnu"
    frontend = f"libexec/gcc/{triple}/17.0.0/cc1plus" + (".exe" if win else "")
    require(platform in ("linux", "windows") and index["schema"] == "cxc.sdk.v1"
            and index["host"] == platform and index["triple"] == triple and index["frontend"] == frontend,
            "wrong hosted frontend location")
    names = {"librarySha256": "share/cxc/library.json",
             "gccSourceSha256": "share/cxc/gcc-source.json",
             "driverInputsSha256": "lib/cxc-bootstrap/inputs.json",
             "frontendSha256": frontend}
    result = {}
    for key, name in names.items():
        part = sdk / name
        require(part.is_file() and not part.is_symlink()
                and part.resolve().is_relative_to(sdk.resolve()), "invalid hosted input " + name)
        result[key] = digest(part)
        require(index["files"].get(name) == result[key], "hosted input changed " + name)
    inputs = json.loads((sdk / names["driverInputsSha256"]).read_bytes())
    require(inputs["schema"] == "cxc.bootstrap.inputs.v1" and inputs["target"] == platform
            and inputs["link"] and set(inputs["sha256"]) == set(inputs["link"]) | {"cppgm_builtin_host_config.h"}
            and all(Path(name).name == name for name in inputs["sha256"]), "invalid hosted link inputs")
    check_files(sdk / "lib/cxc-bootstrap", inputs["sha256"])
    verify_library(sdk, names["librarySha256"], compiler_source)
    verify_cpp2_component(sdk, index, platform, None if allow_missing_cpp2 else compiler_source,
                          allow_missing=allow_missing_cpp2)
    if compiler_source:
        source = compiler_source / "sdk"
        lock = json.loads((source / "gcc.lock.json").read_bytes())
        require(set(lock) == {"snapshot", "sha256", "url"}, "wrong GCC source lock")
        patches = {}
        for pattern in ("gcc/*.inc", "patches/*.patch"):
            matching = list(source.glob(pattern))
            require(bool(matching), "no files for " + pattern)
            for p in matching:
                require(p.is_file() and not p.is_symlink()
                        and p.resolve().is_relative_to(source.resolve()), "invalid input " + str(p))
                patches[p.relative_to(source).as_posix()] = digest(p)
        expected = {"schema": "cxc.source.v1", **lock, "patches": patches}
        actual = json.loads((sdk / names["gccSourceSha256"]).read_bytes())
        require(actual == expected, "CXC hosted sources and checkout differ")
    return result


def compiler_tree(sdk, platform, *, records=None):
    """Bind every compiler file, alias and executable bit, including the target sysroot."""
    inventory = runpy.run_path(str(Path(__file__).with_name("cxc_sdk.py")))["inventory"]
    sdk = sdk.resolve(strict=True)
    files = {}
    for rel, item in inventory(sdk, platform).items():
        if item[0] == "directory":
            continue
        path = sdk / rel
        name = rel.as_posix()
        if any(c in name for c in "\\:\0\r\n"):
            raise ValueError("invalid compiler file name")
        if item[0] == "link":
            files[name] = {"link": item[1]}
        else:
            executable = name.endswith(".exe") if platform == "windows" else bool(item[1] & 0o111)
            files[name] = {"executable": executable, "sha256": digest(path), "size": item[2]}
    if records is not None:
        records.update(files)
    encoded = json.dumps(files, separators=(",", ":"), sort_keys=True).encode()
    return {"format": "cx.compiler-tree/1", "sha256": hashlib.sha256(encoded).hexdigest(),
            "files": len(files), "bytes": sum(f.get("size", 0) for f in files.values())}


def verify(root, platform, source=SOURCE, compiler_source=None, *, compiler_files=None, windows_drives=None):
    windows_drives = windows_drive_roots(windows_drives)
    root = root.resolve(strict=True)
    windows = platform == "windows"
    suffix = ".exe" if windows else ""
    driver = "cxc" + suffix
    native = "cxc-native" + suffix
    cppfront = "cppfront" + suffix
    archives = ("libcxlibc.a", "libcxlibcpp.a", "libcxcabi.a", "libcxcrt.a", "libcxcunwind.a")
    headers = {"freestanding.hpp", "runtime.cppm",
                   "std.cppm", "std.hpp", "memory.hpp", "vector.hpp", "string.hpp", "print.hpp",
                   "decimal.hpp", "ranges.hpp", "thread.hpp", "mutex.hpp"}
    proof = root / "self-host.json"
    payload = proof.read_bytes()
    data = json.loads(payload)
    require(data["format"] == "cx-self-host/2" and data["cpp"] == 29 and data["flags"] == FLAGS,
            "expected the C++29 preview profile")
    require(data["host"] == ("win32" if windows else "linux"), "wrong host")
    require(data["identical"] == {**dict.fromkeys(TOOLS, True), "cxc": True}, "incomplete comparison")
    require(data["sourceSha256"] == source_fingerprint(source, "cx"), "CX source tree changed")
    require(digest(root / "cx.lock") == data["lockSha256"], "workspace lock changed")
    sdk = root / "lib/cxc"
    index = json.loads((sdk / "share/cxc/sdk.json").read_bytes())
    require(index["schema"] == "cxc.sdk.v1" and index["host"] == platform, "wrong SDK")
    hosted = verify_hosted(sdk, index, platform, compiler_source)
    frontend = hosted["frontendSha256"]
    cxc = data["cxc"]
    a, b = cxc["stage1"], cxc["stage2"]
    require(a["products"] == b["products"] and a["objects"] == b["objects"], "CXC outputs differ")
    tree = compiler_tree(sdk, platform, records=compiler_files)
    require(a.get("compilerTree") == b.get("compilerTree") == tree,
            "compiler sysroot or support files differ")
    libs = a.get("compilerLibraries", {})
    require(set(libs) == {"libcxc", "cxclinker"} and libs == b.get("compilerLibraries")
            and all(isinstance(h, str) and re.fullmatch("[0-9a-f]{64}", h) for h in libs.values()),
            "CXC compiler or linker archives differ")
    public = "include/c++/17.0.0/cx/"
    for name in ("memory", "vector", "string", "format", "print", "charconv", "thread", "mutex", "cstdlib"):
        rel = "include/c++/17.0.0/cxlib/" + name
        require(rel in index["files"] and index["files"][rel] == digest(sdk / rel),
                "wrong standard header " + name)
        if compiler_source:
            require(digest(compiler_source / "sdk/libstdcxx/cxlib" / name) == index["files"][rel],
                    "header and source differ for " + name)
    installed = {name[len(public):] for name in index["files"] if name.startswith(public)}
    require(installed.issuperset(headers) and all(Path(n).name == n and Path(n).suffix in
            (".hpp", ".cppm") for n in installed), "invalid CXC runtime headers")
    require(set(b["products"]) == {driver, native, cppfront, *archives, *installed}, "missing CXC product")
    require(data["seed"] == a["cx"] and data["cxcSeed"] == a["producer"]
            and b["cx"] == data["stage1"]["cx"]["sha256"] and b["producer"] == a["products"][driver],
            "the second build did not use the first pair")
    cpp2 = None
    for phase in ("stage1", "stage2"):
        build = cxc[phase]
        require(build.get("hosted") == hosted, "hosted compiler proof differs for " + phase)
        require(build["flags"] == FLAGS and build["compiled"] == len(build["objects"]) > 0
                and build["cached"] == 0 and build["frontend"] == frontend, "wrong CXC inputs")
        cpp2 = verify_cpp2_receipt(build.get("cpp2"), sdk, index, platform, build, compiler_source,
                                   windows_drives=windows_drives)
        for key in TOOLS:
            item = data[phase][key]
            cc = item["compiler"]
            require(item["producer"] == build["cx"] and cc["driverSha256"] == build["producer"] and
                    cc["family"] == "cxc" and cc["frontendSha256"] == frontend and item["cached"] == 0
                    and len(item["objects"]) == item["units"] > 0, "unverified " + key)
    for key, name in TOOLS.items():
        first, second = data["stage1"][key], data["stage2"][key]
        require(first["objects"] == second["objects"], key + " object mismatch")
        require(first["sha256"] == second["sha256"] and re.fullmatch("[0-9a-f]{64}", second["sha256"]),
                name + " differs between stages")
        if key not in LIBRARIES:
            require(digest(root / "bin" / (name + suffix)) == second["sha256"],
                    name + " differs from stage 2")
        with (source / "packages" / key / "cx.toml").open("rb") as manifest:
            pkg = tomllib.load(manifest)
        require(pkg["package"]["cpp"] == 29 and set(pkg["native"]["sources"]) == set(second["objects"]),
                key + " source set changed")
        for file, unit in second["objects"].items():
            require(digest(source / file) == unit["sourceSha256"], file + " changed after bootstrap")
    require((source / "schema/cx.schema.json").read_bytes() == (root / "schema/cx.schema.json").read_bytes(),
            "embedded schema changed")
    require(a["sourceSha256"] == b["sourceSha256"], "CXC generation sources differ")
    if compiler_source:
        require(b["sourceSha256"] == source_fingerprint(compiler_source, "cxc"), "CXC source tree changed")
        for unit in b["objects"]:
            require(digest(compiler_source / unit["source"]) == unit["sourceSha256"],
                    "CXC source changed after bootstrap")
    engine = data["stage2"]["cx"]["compiler"]["engineVersion"]
    for name in (native, driver, cppfront, *archives, *installed):
        if name in archives:
            program = sdk / "lib/gcc" / index["triple"] / engine / name
        elif name in installed:
            program = sdk / "include/c++" / engine / "cx" / name
        elif name == cppfront:
            program = sdk / "libexec/cxc" / name
        else:
            program = sdk / "bin" / name
        require(digest(program) == b["products"][name] == index["files"][program.relative_to(sdk).as_posix()],
                name + " differs from stage 2 or the SDK inventory")
        if name in installed and compiler_source:
            require(digest(compiler_source / "sdk/runtime/include/cx" / name) == b["products"][name],
                    "installed header and source differ")
    return {"cpp": 29, "driver": "cxc", "flags": FLAGS, "proofSha256": hashlib.sha256(payload).hexdigest(), "hosted": hosted,
            "compilerTree": tree, "cpp2": cpp2,
            "cxUnits": sum(data["stage2"][key]["units"] for key in TOOLS), "cxcUnits": b["compiled"]}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("prefix", type=Path)
    parser.add_argument("--platform", choices=["windows", "linux"], required=True)
    parser.add_argument("--cxc-source", type=Path)
    parser.add_argument("--windows-drive", action="append", metavar="DRIVE=ROOT",
                        help="explicit local root for a Windows receipt drive; repeat for each drive")
    args = parser.parse_args()
    try:
        drives = parse_windows_drives(args.windows_drive)
    except ValueError as error:
        parser.error(str(error))
    print(json.dumps(verify(args.prefix, args.platform, compiler_source=args.cxc_source, windows_drives=drives)))
