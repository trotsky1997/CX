"""Validate the two CX workspace generations before packaging any binaries."""
import argparse
import hashlib
import json
from pathlib import Path
import tomllib

SOURCE = Path(__file__).resolve().parents[1]
TOOLS = {"cx": "cx", "worker": "cx-clang-worker", "launcher": "cx-launcher"}
FLAGS = ["-std=c++29", "-fmodules", "-freflection", "-fcontracts",
         "-fcontract-evaluation-semantic=enforce", "-fpattern-matching"]


def source_fingerprint(root, project):
    groups = (["cx.toml", "src", "packages", "schema", "support", "third_party/include"]
              if project == "cx" else
              ["cx.toml", "sdk/packages", "sdk/runtime", "dev/src",
               "dev/cppgm.cpp", "dev/cxc.cpp", "dev/cxc.manifest", "dev/cxc_platform.h"])
    files = {}
    for name in groups:
        source = root / name
        for p in sorted(source.rglob("*")) if source.is_dir() else [source]:
            rel = p.relative_to(root)
            if any(x in rel.parts for x in (".cx", "__pycache__", "gcm.cache", ".git")):
                continue
            if p.suffix not in {".cpp", ".cc", ".h", ".hpp", ".in", ".inc", ".ipp", ".manifest", ".def",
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


def verify(root, platform, source=SOURCE, compiler_source=None):
    root = root.resolve(strict=True)
    windows = platform == "windows"
    suffix = ".exe" if windows else ""
    driver = "cxc" + suffix
    native = "cxc-native" + suffix
    archives = ("libcxc-freestanding.a", "libcxabi.a", "libcxrt.a")
    headers = {"freestanding.hpp", "runtime.cppm"}
    proof = root / "self-host.json"
    data = json.loads(proof.read_bytes())
    require(data["format"] == "cx-self-host/2" and data["cpp"] == 29 and data["flags"] == FLAGS,
            "expected the C++29 preview profile")
    require(data["host"] == ("win32" if windows else "linux"), "wrong host")
    require(data["identical"] == {**dict.fromkeys(TOOLS, True), "cxc": True}, "incomplete comparison")
    require(data["sourceSha256"] == source_fingerprint(source, "cx"), "CX source tree changed")
    require(digest(root / "cx.lock") == data["lockSha256"], "workspace lock changed")
    sdk = root / "lib/cxc"
    index = json.loads((sdk / "share/cxc/sdk.json").read_bytes())
    require(index["schema"] == "cxc.sdk.v1" and index["host"] == platform, "wrong SDK")
    frontend = digest(sdk / index["frontend"])
    require(index["files"][index["frontend"]] == frontend, "hosted frontend changed")
    cxc = data["cxc"]
    a, b = cxc["stage1"], cxc["stage2"]
    require(a["products"] == b["products"] and a["objects"] == b["objects"], "CXC outputs differ")
    public = "include/c++/17.0.0/cx/"
    installed = {name[len(public):] for name in index["files"] if name.startswith(public)}
    require(installed.issuperset(headers) and all(Path(n).name == n and Path(n).suffix in
            (".hpp", ".cppm") for n in installed), "invalid CXC runtime headers")
    require(set(b["products"]) == {driver, native, *archives, *installed}, "missing CXC product")
    require(data["seed"] == a["cx"] and data["cxcSeed"] == a["producer"]
            and b["cx"] == data["stage1"]["cx"]["sha256"] and b["producer"] == a["products"][driver],
            "the second build did not use the first pair")
    for phase in ("stage1", "stage2"):
        build = cxc[phase]
        require(build["flags"] == FLAGS and build["compiled"] == len(build["objects"]) > 0
                and build["cached"] == 0 and build["frontend"] == frontend, "wrong CXC inputs")
        for key in TOOLS:
            item = data[phase][key]
            cc = item["compiler"]
            require(item["producer"] == build["cx"] and cc["driverSha256"] == build["producer"] and
                    cc["family"] == "cxc" and cc["frontendSha256"] == frontend and item["cached"] == 0
                    and len(item["objects"]) == item["units"] > 0, "unverified " + key)
    for key, name in TOOLS.items():
        first, second = data["stage1"][key], data["stage2"][key]
        require(first["objects"] == second["objects"], key + " object mismatch")
        require(digest(root / "bin" / (name + suffix)) == second["sha256"] == first["sha256"],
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
    for name in (native, driver, *archives, *installed):
        if name in archives:
            program = sdk / "lib/gcc" / index["triple"] / engine / name
        elif name in installed:
            program = sdk / "include/c++" / engine / "cx" / name
        else:
            program = sdk / "bin" / name
        require(digest(program) == b["products"][name] == index["files"][program.relative_to(sdk).as_posix()],
                name + " differs from stage 2 or the SDK inventory")
        if name in installed and compiler_source:
            require(digest(compiler_source / "sdk/runtime/include/cx" / name) == b["products"][name],
                    "installed header and source differ")
    return {"cpp": 29, "driver": "cxc", "flags": FLAGS, "proofSha256": digest(proof),
            "cxUnits": sum(data["stage2"][key]["units"] for key in TOOLS), "cxcUnits": b["compiled"]}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("prefix", type=Path)
    parser.add_argument("--platform", choices=["windows", "linux"], required=True)
    parser.add_argument("--cxc-source", type=Path)
    args = parser.parse_args()
    print(json.dumps(verify(args.prefix, args.platform, compiler_source=args.cxc_source)))
