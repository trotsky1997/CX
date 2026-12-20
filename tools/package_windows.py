#!/usr/bin/env python3
"""Assemble the native Windows SDK from hash-pinned inputs and a joint CX/CXC bootstrap."""

from __future__ import annotations
import argparse
import concurrent.futures
import hashlib
import json
import os
import runpy
from pathlib import Path
import shutil
import subprocess
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
release_ignore = runpy.run_path(str(Path(__file__).with_name("release_inputs.py")))["ignore_patterns"]
select_tools = runpy.run_path(str(HERE / "windows_contents.py"))["stage"]
LOCK = HERE / "windows-lock.json"
INPUTS = json.loads(LOCK.read_text(encoding="utf-8"))
ROOT = HERE.parent


def digest(file):
    with file.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def verify(file, expected):
    if file.is_symlink() or not file.is_file() or digest(file) != expected:
        raise ValueError(f"unexpected or missing input {file}")


def check_inputs(cache, download):
    cache.mkdir(parents=True, exist_ok=True)
    def fetch(entry):
        name = entry["archive"]
        if Path(name).name != name:
            raise ValueError(name)
        dest = cache / name
        if not dest.exists() and download:
            with tempfile.TemporaryDirectory(dir=cache) as scratch:
                tmp = Path(scratch) / "download"
                subprocess.run(["curl", "--disable", "--fail", "--location", "--proto", "=https",
                                "--retry","2","--max-time","300","--silent","--show-error","--output",str(tmp),
                                entry["url"]], check=True)
                verify(tmp,entry["sha256"])
                tmp.replace(dest)
        verify(dest,entry["sha256"])
    with concurrent.futures.ThreadPoolExecutor(max_workers=5) as pool:
        list(pool.map(fetch,INPUTS["packages"].values()))


def install_certificates(sdk, saved):
    path = sdk/"etc/pki/ca-trust/extracted"
    if saved:
        for name, expected in INPUTS["trustFiles"].items():
            source = saved/name
            verify(source,expected)
            shutil.copyfile(source,path/name)
    elif os.name == "nt":
        for name,kind,purpose in (("openssl/ca-bundle.trust.crt","openssl-bundle",None),
                ("pem/tls-ca-bundle.pem","pem-bundle","server-auth"),
                ("pem/email-ca-bundle.pem","pem-bundle","email"),
                ("pem/objsign-ca-bundle.pem","pem-bundle","code-signing"),
                ("java/cacerts","java-cacerts","server-auth")):
            args = [str(sdk/"bin/trust.exe"), "extract", "--format="+kind,
                    "--filter="+("ca-anchors" if purpose else "certificates"), "--overwrite"]
            if kind!="java-cacerts":
                args.append("--comment")
            if purpose:
                args+=["--purpose",purpose]
            subprocess.run([*args,str(path/name)],check=True,
                           env={**os.environ,"P11_KIT_NO_USER_CONFIG":"1"})
    else:
        raise RuntimeError("supply the extracted MSYS2 trust files with --certificates")
    verify(path/"pem/tls-ca-bundle.pem",INPUTS["trustFiles"]["pem/tls-ca-bundle.pem"])
    for name in ("cert.pem","certs/ca-bundle.crt"):
        shutil.copyfile(path/"pem/tls-ca-bundle.pem",sdk/"etc/ssl"/name)
    shutil.copyfile(path/"openssl/ca-bundle.trust.crt",sdk/"etc/ssl/certs/ca-bundle.trust.crt")


def package_files(sdk):
    for p in sorted(sdk.rglob("*")):
        if p.is_symlink():
            raise ValueError(f"unexpected symlink {p}")
        if p.is_file():
            yield p.relative_to(sdk).as_posix(), p


def assemble(sdk,cache,certificates):
    tar = shutil.which("bsdtar") or shutil.which("tar")
    if not tar:
        raise SystemExit("need bsdtar with zstd support")
    if sdk.exists():
        raise SystemExit(f"{sdk} already exists. Use a new SDK directory or --reuse")
    with tempfile.TemporaryDirectory(dir=sdk.parent) as temporary:
        work=Path(temporary)
        for key,entry in INPUTS["packages"].items():
            role=key.split(":")[0]
            if role=="ast-grep":
                continue
            prefix={"msys":"usr","ucrt64":"ucrt64","clang64":"clang64"}[role]
            archive=cache/entry["archive"]
            # Metapackages contain only package database metadata.
            entries=subprocess.check_output([tar,"-tf",archive]).splitlines()
            if any(item.startswith((prefix+"/").encode()) for item in entries):
                subprocess.run([tar,"-xf",archive,"-C",work,prefix],check=True)
        # The host links with the LLVM and Clang import libraries. Exclude
        # the optional static LLVM libraries and Python test/bytecode trees.
        prepared=work/"ucrt64"
        for p in (prepared/"lib").glob("*.a"):
            if p.name.startswith(("libLLVM","libclang")) and not p.name.endswith(".dll.a"):
                p.unlink()
        for d in sorted((prepared/"lib").glob("python3.*")):
            for child in ("test","idlelib","ensurepip"):
                if (d/child).is_dir():
                    shutil.rmtree(d/child)
            for pyc in list(d.rglob("__pycache__")):
                if pyc.is_dir():
                    shutil.rmtree(pyc)
        for group in ("usr/share/licenses","clang64/share/licenses"):
            if (work/group).is_dir():
                shutil.copytree(work/group,prepared/"share/licenses"/group.split("/")[0])
        msys=prepared/"msys/usr/bin"
        msys.mkdir(parents=True)
        for file in (work/"usr/bin").iterdir():
            if file.name in ("bash.exe","dash.exe","diff.exe","sed.exe","grep.exe") or file.suffix==".dll":
                shutil.copyfile(file,msys/file.name)
        shutil.copyfile(msys/"bash.exe",msys/"sh.exe")
        clang=work/"clang64"
        for name in ("libc++.dll","libunwind.dll","libclang_rt.asan_dynamic-x86_64.dll"):
            shutil.copyfile(clang/"bin"/name,prepared/"bin"/name)
        runtime=prepared/"lib/clang/23"
        target=runtime/"lib/x86_64-w64-windows-gnu"
        target.mkdir(parents=True,exist_ok=True)
        (runtime/"share").mkdir(exist_ok=True)
        rt=clang/"lib/clang/23"
        for p in (rt/"lib/windows").iterdir():
            if ".asan" in p.name or ".ubsan" in p.name:
                shutil.copyfile(p,target/p.name.replace("-x86_64",""))
        for p in (rt/"share").glob("*asan*"):
            shutil.copyfile(p,runtime/"share"/p.name)
        shutil.copytree(rt/"include/sanitizer",runtime/"include/sanitizer",dirs_exist_ok=True)
        subprocess.run([tar,"-xf",cache/"ast.tgz","-C",work,"package/ast-grep.exe"],check=True)
        verify(work/"package/ast-grep.exe",INPUTS["astGrepBinary"])
        shutil.copyfile(work/"package/ast-grep.exe",prepared/"bin/ast-grep.exe")
        shutil.copyfile(cache/"LICENSE.ast-grep",prepared/"share/licenses/LICENSE.ast-grep")
        shutil.copyfile(LOCK,prepared/"windows-lock.json")
        install_certificates(prepared,certificates)
        selected = work/"selected"
        select_tools(prepared, selected)
        selected.rename(sdk)


def bundle(sdk,build,out):
    proof = runpy.run_path(str(HERE/"verify_host.py"))["verify"](build,"windows")
    cxc = build/"lib/cxc"
    shutil.copyfile(build/"self-host.json",sdk/"self-host.json")
    verify(sdk/"windows-lock.json",digest(LOCK))
    for exe in ("cx.exe","cx-clang-worker.exe"):
        shutil.copyfile(build/"bin"/exe,sdk/"bin"/exe)
    # Stock GCC also provides the two target-prefixed executables. Preserve
    # them intact. The short driver names must work in arbitrary SDK folders.
    # MSYS2 archives store driver aliases as hard links. Replacing a file
    # through a new inode is necessary to avoid overwriting the real compiler.
    with tempfile.TemporaryDirectory(dir=sdk/"bin") as scratch:
        for name in ("gcc","g++","cc","c++"):
            p=Path(scratch)/f"{name}.exe"
            shutil.copyfile(build/"bin/cx-launcher.exe",p)
            p.replace(sdk/"bin"/p.name)
    for name,sha in INPUTS["compilerBinaries"].items():
        verify(sdk/"bin"/name,sha)
    for rel in ("support","examples","schema","cx-index","third_party/licenses","third_party/include/nlohmann"):
        src=ROOT/rel
        shutil.copytree(src,sdk/rel,dirs_exist_ok=True,
                        ignore=release_ignore(".cx",".git","cx.lock",".cx-index.lock","__pycache__"))
    if (ROOT/"docs/windows.md").is_file():
        shutil.copyfile(ROOT/"docs/windows.md",sdk/"README.md")
    compiler = runpy.run_path(str(HERE/"cxc_sdk.py"))["stage"](cxc,sdk/"lib/cxc","windows")
    entries={}
    pkg=INPUTS["packages"]
    for name,file in package_files(sdk):
        if name=="toolchain.json":
            continue
        entries[name]={"sha256":digest(file),"size":file.stat().st_size,"executable":name.endswith(".exe")}
    json_data={"format":"cx-sdk/1","platform":"windows-x64-gnu","entry":"bin/cx.exe",
               "compiler":pkg["ucrt64:gcc"]["version"].rsplit("-",1)[0],
               "clang":"clang version "+pkg["ucrt64:clang"]["version"].rsplit("-",1)[0],
               "cx":"0.1.0-dev","components":"windows-lock.json","files":entries}
    json_data["selfHost"]=proof
    json_data.update(compiler)
    index=sdk/"toolchain.json"
    index.write_text(json.dumps(json_data,sort_keys=True,separators=(",",":"))+"\n",
                     encoding="utf-8",newline="\n")
    out.mkdir(parents=True,exist_ok=True)
    archive=out/"cx-windows-x64-sdk.zip"
    tmp=archive.with_suffix(".zip.pending")
    with zipfile.ZipFile(tmp,"w",compression=zipfile.ZIP_DEFLATED,compresslevel=5,allowZip64=True) as z:
        for name,file in package_files(sdk):
            item=zipfile.ZipInfo("cx-sdk/"+name,(2026,12,20,0,0,0))
            item.create_system=0
            item.external_attr=32
            item.compress_type=zipfile.ZIP_DEFLATED
            z.writestr(item,file.read_bytes(),compresslevel=5)
    tmp.replace(archive)
    output={"file":archive.name,"files":len(entries),"archiveSha256":digest(archive),
            "manifestSha256":digest(index),"bytes":archive.stat().st_size,
            "unpackedBytes":index.stat().st_size+sum(e["size"] for e in entries.values())}
    output["binaryHash"]=digest(sdk/"bin/cx.exe")
    launcher=(HERE/"use-cx.ps1.in").read_text(encoding="utf-8")
    for token,key in [("@ARCHIVE@","archiveSha256"),("@MANIFEST@","manifestSha256"),("@BINARY@","binaryHash")]:
        if launcher.count(token)!=1:
            raise ValueError(f"wrong number of {token} tokens")
        launcher=launcher.replace(token,output[key])
    (out/"use-cx.ps1").write_text(launcher,encoding="utf-8",newline="\n")
    (out/"windows-delivery.json").write_text(json.dumps(output,indent=2)+"\n")
    (out/"cx-windows-x64-sdk.toolchain.sha256").write_text(output["manifestSha256"]+"  toolchain.json\n")
    print(json.dumps(output),flush=True)


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--cache",type=Path)
    cli.add_argument("--sdk",type=Path,required=True)
    cli.add_argument("--reuse",action="store_true",help="reuse a prepared compiler tree")
    cli.add_argument("--base-sdk", type=Path, help="take selected tools from an existing full SDK")
    cli.add_argument("--base-sha256", help="trusted toolchain.json SHA-256 of the base SDK")
    cli.add_argument("--download",action="store_true")
    cli.add_argument("--certificates",type=Path)
    cli.add_argument("--host","--build",dest="build",type=Path,help="joint CX and CXC stage 2 prefix")
    cli.add_argument("--out",type=Path)
    args=cli.parse_args()
    if args.base_sdk:
        if not args.base_sha256 or args.reuse or args.download:
            cli.error("--base-sdk requires a pin via --base-sha256 and a new SDK directory")
        if args.sdk.exists() or args.sdk.is_symlink():
            cli.error("--sdk must name a new directory")
        args.sdk.parent.mkdir(parents=True,exist_ok=True)
        with tempfile.TemporaryDirectory(dir=args.sdk.parent) as work:
            stage = Path(work)/"selected"
            select_tools(args.base_sdk, stage, manifest_sha256=args.base_sha256)
            verify(stage/"windows-lock.json", digest(LOCK))
            stage.rename(args.sdk)
    elif args.base_sha256:
        cli.error("supply --base-sdk for this digest")
    elif not args.reuse:
        if not args.cache:
            cli.error("--cache is required unless reusing an existing SDK")
        check_inputs(args.cache.resolve(),args.download)
        args.sdk.parent.mkdir(parents=True,exist_ok=True)
        assemble(args.sdk.resolve(),args.cache.resolve(),args.certificates)
    if args.build:
        if not args.out:
            cli.error("supply --out for packaging")
        bundle(args.sdk.resolve(),args.build.resolve(),args.out.resolve())
