#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Reproduce the CX-side S40strict G0 input inventory, without invoking a compiler."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tomllib

W_RECEIPT = "61c4f5ecdb6663f5114b3f87924fbbf61f1ae1c3ca9de463d0a5f1bea57f3d0d"
STAGES = (
    ("S40", "9f3d8adb65294ce1c870ec15ef84bd293b86f42c"),
    ("S40blood", "105cd165e0396a6c01a7fea6c98f7f0a8d746d5e"),
    ("S40header", "7be1dd98297f9b1093a62fac33beac9d8f494564"),
    ("S40strict", "285c0eff64b74be3861a0e6fb82b8dd1e2812fcb"),
)


def check(ok, message):
    if not ok:
        raise ValueError(message)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def encode(value):
    return json.dumps(value, sort_keys=True, separators=(",", ":"), ensure_ascii=False,
                      allow_nan=False).encode()


def physical(file, limit=16 << 20, digest=None):
    file = Path(file)
    check(file.is_absolute() and file.resolve(strict=True) == file and file.is_file() and
          0 < file.stat().st_size <= limit, "expected bounded, canonical input")
    raw = file.read_bytes()
    check(len(raw) <= limit and (digest is None or sha(raw) == digest), "physical input digest differs")
    return raw


def relative(name):
    check(isinstance(name, str) and re.fullmatch(r"[A-Za-z0-9_./+-]+",name) and
          not any(p in ("", ".", "..") for p in name.split("/")), "invalid project-relative path")
    return name


def input_names(deps, root, generated, sysroot, external):
    result = {}
    for entry in deps["inputs"]:
        p = Path(entry["path"])
        if p.is_relative_to(generated):
            check(p.suffix == ".bmi", "unknown generated W input")
        elif p.is_relative_to(root):
            if ".." in p.parts:
                p = p.resolve(strict=True)
            name = relative(p.relative_to(root).as_posix())
            check(not name.startswith(".cx/"), "unclassified generated W input")
            check(result.setdefault(name, entry["sha256"]) == entry["sha256"], "inconsistent compiler input")
        else:
            check(p.is_relative_to(sysroot) or any(p.is_relative_to(b) for b in external),
                  "unclassified input outside SDK, project and ABI")
    return result


def module_info(row, deps):
    if "moduleReport" not in row:
        check(not row["source"].endswith(".cppm") and "--module-ordinary" not in row["argv"],
              "missing W module report")
        return None
    report = json.loads(physical(row["moduleReport"], digest=row["moduleReportSha256"]))
    check(report["schema"] == "cxc.native-ordinary-module.v1" and report["kind"] == "provider" and
          report["accepted"] is report["validatedBmi"] is True and report["target"] == "linux-x64" and
          report["source"] == row["source"] and report["object"] == row["stagedObject"] and
          report["objectBytes"] == row["objectBytes"] and "--module-ordinary" in row["argv"] and
          "--module-provider=" + report["module"] in row["argv"] and
          "--module-bmi=" + report["bmi"] in row["argv"], "W module identity differs")
    check(len(physical(row["bmi"], digest=row["bmiSha256"])) == report["bmiBytes"], "W BMI size differs")
    imported = []
    for edge in report["imports"]:
        check(type(edge["reexport"]) is bool and
              "--module-import=" + edge["name"] + "=" + edge["bmi"] in row["argv"] and
              any(i["path"] == edge["bmi"] and i["bytes"] == edge["bmiBytes"] for i in deps["inputs"]),
              "unbound W import")
        imported.append({"name":edge["name"],"reexport":edge["reexport"]})
    return {"name":report["module"], "imports":imported, "bmiSha256":row["bmiSha256"]}


def capture(file):
    """Read the already-admitted W observation and its dependency and module sidecars, once."""
    doc = json.loads(physical(file, digest=W_RECEIPT))
    check(doc["schema"] == "cx-native-self-bootstrap-attempt/2" and doc["stage"] == "S40" and
          doc["safety"] == "ordinary-native" and doc["product"] == "cx" and doc["status"] == "produced" and
          doc["fullProductAccepted"] is True and doc["entryProbe"] is None, "expected delivered ordinary CX")
    root = Path(doc["sourceRoot"])
    plan = json.loads(physical(doc["plan"]["stdout"], digest=doc["plan"]["stdoutSha256"]))
    inventory = doc["sourceInventory"]
    closure = doc["nativeClosure"]
    order = inventory["order"]
    check(plan["roots"] == ["cx"] and plan["order"] == order and len(set(order)) == len(order) == 18 and
          inventory["complete"] is True and inventory["target"] == "linux-x64" and
          set(closure["archives"]) == set(order) - {"cx"} and closure["execution"]["exitCode"] == 0,
          "W package or product shape differs")
    packages, authored = [], []
    for name in order:
        package = plan["packages"][name]
        manifest = relative(package["path"]) + "/cx.toml"
        native = package["config"]["native"]
        packages.append({"name":name,"manifest":manifest,"sha256":sha(physical(root/manifest)),
                         "count":len(native["sources"])})
        authored.extend(f"tu/{name}/{relative(path)}" for path in native["sources"])
    check(authored == [r["id"] for r in inventory["actions"]] and len(authored) == 958,
          "W authored source inventory differs")
    by_id = {r["id"]:r for r in closure["attempts"]}
    check(len(by_id) == len(closure["attempts"]) == len(set(authored)) and set(by_id) == set(authored),
          "missing or repeated W compile")
    sysroot = Path(doc["seedCompiler"]).parents[1] / "sysroot"
    generated = Path(closure["attempts"][0]["stagedObject"]).parent
    external = [Path(p) for p in closure["externalIncludes"]]
    files, units = {}, []
    for declared in inventory["actions"]:
        key = declared["id"]
        row = by_id[key]
        _, name, source = key.split("/", 2)
        check(declared["present"] is True and name == declared["target"] and
              row["source"] == declared["source"] == str(root / source) and
              row["exitCode"] == 0 and row["argv"][0] == doc["seedCompiler"] and
              row["argv"].count("-c") == 1 and "--strict" not in row["argv"], "invalid W command")
        deps = json.loads(physical(row["dependencyFacts"], digest=row["dependencySha256"]))
        check(deps["schema"] == "cxc.native-tu-dependencies.v1" and deps["cxxEdition"] == 29 and
              deps["accepted"] is deps["complete"] is True and deps["safety"] == "ordinary-native" and
              deps["object"] == row["stagedObject"] and deps["objectBytes"] == row["objectBytes"] and
              deps["source"] == row["source"], "mismatched W dependencies")
        inputs = input_names(deps, root, generated, sysroot, external)
        check(inputs.get(source) == row["sourceSha256"], "W source differs from consumed bytes")
        for path, digest in inputs.items():
            check(files.setdefault(path,digest) == digest, "W consumed inconsistent source images")
        unit = {"id":key, "receiptRowSha256":sha(encode(row)), "inputIds":sorted(inputs)}
        module = module_info(row, deps)
        if module:
            unit["module"] = module
        units.append(unit)
    names = {name:i for i,name in enumerate(sorted(files))}
    for unit in units:
        unit["inputIds"] = [names[p] for p in unit["inputIds"]]
    return {"schema":"cx.s40strict-g0-baseline.v1", "origin":"S40", "safety":"ordinary-native",
            "receiptSha256":W_RECEIPT, "planSha256":doc["plan"]["stdoutSha256"],
            "workspaceSha256":sha(physical(root/"cx.toml")), "packages":packages, "actions":units,
            "inputs":[{"path":name,"sha256":files[name]} for name in names]}


# Reviewed deltas apply only to the exact, ordered Git snapshots above. New
# source paths cannot inherit reasons by prefix, suffix or package membership.
NOTES = {
    "S40blood": (
        ("将 Cap’n Proto 命令行位置投影拆为独立字段表，保留偏移、行、列。",
         "src/capnp_cli_location.hpp src/capnp_cli_schema_projection.hpp"),
        ("注册 --impact 并限制其只用于显式普通 Native 构建或测试。",
         "src/main.cpp src/commands.cpp src/cx.hpp"),
        ("在同一编译动作写出和核验语义影响报告，拒绝失败动作留下的成功报告。",
         "src/diagnostic.cpp src/native_production_facts.hpp"),
        ("分别解释声明、已检查定义和 LowIR 变化，不授予额外复用权限。",
         "src/native_declaration_impact.hpp src/native_definition_impact.hpp src/native_lowered_impact.hpp"),
        ("绑定增量实物与影响报告，按阶段记录检查、编译、归档和链接工作。",
         "src/native_incremental_cache.hpp src/native_incremental_execution.hpp src/native_ordinary_execution.hpp"),
        ("校验显式测试用例和运行器，记录测试选择与实际结果，不因映像未变跳过执行。",
         "src/native_package_dag.hpp src/runner.cpp"),
        ("用显式时钟、文件服务记录调用结果与历史，区分执行失败和保存失败。",
         "src/scenario.cpp src/scenario_observation.hpp src/service_clock.hpp"),
        ("由单调时钟判定工作进程期限，并向所有者传递读钟错误。",
         "src/native_api_worker_launch.cpp src/worker_deadline.hpp"),
        ("在日志模块全局片段提前声明 deque 和 map，保持导入顺序独立。",
         "support/cx/logging.cppm"),
        ("JUnit 注册问题保留唯一套件标签，冲突时使用稳定序号。",
         "support/cx/test/junit_report.cpp"),
        ("UTF-8 增量文本直接引入 optional。", "support/cx/core/incremental_utf8_text.hpp"),
        ("模型模式直接引入 stdexcept。", "support/cx/model/schema.hpp"),
    ),
    "S40header": (
        ("分解缓存验证及重算统计，减少重复依赖解析，保留输入与缺失候选复核。",
         "src/build.cpp src/native_incremental_cache.hpp src/native_ordinary_execution.hpp"),
        ("将文档、失败和路径类型从全局命令头分离，路径转换显式依赖两类接口。",
         "src/cx.hpp src/document.hpp src/filesystem.hpp src/path_conversion.cpp"),
        ("内容摘要只依赖字符串接口。", "src/content_hash.cpp"),
        ("拆出 CPS 值类型，缩小组件读取、CMake、pkg-config、可重定位路径和搜索接口依赖。",
         "src/cps.hpp src/cps_values.hpp src/cps_component.cpp src/cps_cmake_consumer.hpp "
         "src/cps_pkgconfig_export.hpp src/cps_relocatable_install_paths.hpp src/cps_search_work.hpp"),
        ("将 CPS 安装实现移回唯一调用单元，删除原实现头。",
         "src/cps_command.cpp src/cps_native_install.hpp"),
        ("直接引入移动工具及 Windows 路径处理所需标准头。",
         "src/cps_pkgconfig_export.cpp src/cps_relocatable_install_paths.cpp"),
        ("将标准文档表移入实现文件，去除独立实现头。",
         "src/doc_standard.cpp src/doc_standard.hpp"),
        ("编辑器协议、调试和补全接口按需引入文档、路径和流，移除命令总头依赖。",
         "src/editor_capabilities.cpp src/editor_cxtsp.hpp src/editor_dap_client.hpp "
         "src/editor_dap_local_value_paging.hpp src/editor_dap_value_views.hpp src/editor_ipc.hpp "
         "src/editor_protocol.hpp src/editor_regex_completion.hpp src/editor_semantic_delta.hpp "
         "src/editor_tsp_client.cpp src/editor_tsp_client.hpp"),
        ("能力目录改用直接标准类型，不再为字符串和向量引入命令模型。",
         "src/feature_catalog.cpp src/feature_catalog.hpp"),
        ("MSVC 元数据接口按需引入路径和文档类型，参数实现显式引入工具头。",
         "src/msvc_compile_context_for_editor.cpp src/msvc_compile_context_for_editor.hpp "
         "src/msvc_config_material_roles.cpp src/msvc_config_material_roles.hpp src/msvc_import_library_plan.hpp "
         "src/msvc_incremental.hpp src/msvc_library_kind.hpp src/msvc_link_argument_roles.cpp "
         "src/msvc_link_argument_roles.hpp src/msvc_linker_diagnostic_context.hpp src/msvc_material.hpp "
         "src/msvc_module_partitions.hpp src/msvc_pch.hpp src/msvc_project_include_context.hpp "
         "src/msvc_response_reader.hpp src/msvc_runtime_dll_stage.hpp"),
    ),
    "S40strict": (
        ("增加显式 S40strict 入口并独立分派，普通构建与维护种子均不能充当 Strict 产品。",
         "src/main.cpp src/commands.cpp"),
        ("共享项目源、P1689 发现和显式 ABI 选择，禁止沿用普通的策略延期和安装包对象。",
         "src/native_package_dag.hpp src/native_ordinary_module_graph.hpp src/native_ordinary_abi.hpp"),
        ("建立独占尝试目录，逐单元传递 --strict 并保存原始证据，跨单元及共享 ABI 未证即停。",
         "src/native_strict_bootstrap.hpp"),
    ),
}

# Each new input has a concrete include site. This attests source spelling,
# not post-S40 physical inclusion in a not-yet-executed Strict action.
ADDITIONS = {
    "src/capnp_cli_location.hpp":"src/capnp_cli_schema_projection.hpp",
    "src/native_declaration_impact.hpp":"src/native_ordinary_execution.hpp",
    "src/native_definition_impact.hpp":"src/native_ordinary_execution.hpp",
    "src/native_lowered_impact.hpp":"src/native_ordinary_execution.hpp",
    "src/scenario_observation.hpp":"src/scenario.cpp",
    "src/service_clock.hpp":"src/scenario_observation.hpp",
    "src/worker_deadline.hpp":"src/native_api_worker_launch.cpp",
    "src/document.hpp":"src/path_conversion.cpp",
    "src/cps_values.hpp":"src/cps_component.cpp",
    "src/native_strict_bootstrap.hpp":"src/commands.cpp",
}
REMOVED = {"src/doc_standard.hpp", "src/cps_native_install.hpp"}
BASELINE_SHA = "5ec441cde02e9c04c35ebc48754e69a1c2c8d851f5f279a54a3ad09edea45fc9"
STRICT_RECEIPT = "2ec98dff24e097be7bd785883c1f69a4385d4ceea9dafc32bb2d3a0f5e01b6b0"
STRICT_ATTEMPT = "aaf6fd49e639c9ffe3687d801a46ef74d6b732307713b90d804dc2c8f7f5f1d8"


def baseline_files(baseline):
    result = {i["path"]:i["sha256"] for i in baseline["inputs"]}
    result.update({i["manifest"]:i["sha256"] for i in baseline["packages"]})
    result["cx.toml"] = baseline["workspaceSha256"]
    return result


def execution_order(baseline, schedule):
    units = {row["id"]: row for row in baseline["actions"]}
    ids = [row["id"] for row in schedule]
    check(len(ids) == len(units) and set(ids) == set(units), "changed Strict action selection")
    known, moved = set(), []
    for index, (before, live) in enumerate(zip(units, schedule)):
        key = live["id"]
        if key != before:
            moved.append({"position":index, "authored":before, "scheduled":key})
        module = units[key].get("module")
        if not module:
            check(live["module"] == "" and live["imports"] == [] and live["moduleScan"] is None,
                  "unexpected module scan")
            continue
        imports = module["imports"]
        names = [item["name"] for item in imports]
        scan = live["moduleScan"]
        check(live["module"] == module["name"] and live["imports"] == names and
              set(names) <= known and live["module"] not in known and len(scan["rules"]) == 1,
              "missing, repeated or misordered Strict interface")
        rule = scan["rules"][0]
        check(rule["provides"] == [{"logical-name":module["name"], "is-interface":True}] and
              rule.get("requires",[]) == [{"logical-name":name} for name in sorted(names)] and
              rule["x-cxc-imports"] == [{"logical-name":e["name"],"reexport":e["reexport"]} for e in imports],
              "provider or export visibility differs from W")
        known.add(live["module"])
    return moved


def strict_snapshot(baseline, receipt):
    """Bind the already replayed first refusal. No product or new BMI validation is implied."""
    doc = json.loads(physical(receipt, digest=STRICT_RECEIPT))
    check(doc["stage"] == "S40strict" and doc["safety"] == "strict" and doc["status"] == "blocked" and
          doc["fullProductAccepted"] is False and not doc.get("nativeClosure") and
          doc["entryProbe"] is None and doc["build"]["nativeCompiles"] == 1 and
          doc["build"]["nativeLinks"] == 0, "not the expected blocked Strict attempt")
    root = Path(doc["sourceRoot"])
    inventory = doc["sourceInventory"]
    order = [item["name"] for item in baseline["packages"]]
    check(inventory["order"] == order and inventory["complete"] is True and
          [i["id"] for i in inventory["actions"]] == [u["id"] for u in baseline["actions"]],
          "Strict declaration order differs from W")
    plan = json.loads(physical(doc["plan"]["stdout"], digest=doc["plan"]["stdoutSha256"]))
    for item in baseline["packages"]:
        name = item["name"]
        cfg = plan["packages"][name]["config"]
        check([f"tu/{name}/{rel}" for rel in cfg["native"]["sources"]] ==
              [a["id"] for a in inventory["actions"] if a["target"] == name],
              "Strict plan source selection differs")
    build = json.loads(physical(doc["build"]["stdout"], digest=doc["build"]["stdoutSha256"]))
    pointer = build["safety"]["nativeStrictBootstrap"]
    folder = Path(pointer["path"]).parent
    check(pointer["digest"] == STRICT_ATTEMPT and folder.parent == root/".cx/native-strict-bootstrap" and
          Path(pointer["path"]) == folder/"attempt.json", "unrelated Strict artifact directory")
    attempt = json.loads(physical(pointer["path"], digest=STRICT_ATTEMPT))
    check(attempt["stage"] == "S40strict" and attempt["sourceRoot"] == str(root) and
          attempt["target"] == "linux-x64" and attempt["status"] == "blocked" and
          attempt["planned"] == len(inventory["actions"]) == 958 and attempt["reused"] == 0 and
          not attempt["linked"] and attempt["attempted"] == 1 and attempt["unattempted"] == 957,
          "wrong Strict attempt counts")
    moved = execution_order(baseline, attempt["schedule"])
    [first] = attempt["actions"]
    flags = first["argv"]
    check(first["id"] == attempt["schedule"][0]["id"] and first["exitCode"] != 0 and
          first["validated"] is True and flags.count("--strict") == 1 and "--module-ordinary" not in flags and
          "--safety-report="+first["safetyReport"] in flags and "--diagnostic-facts="+first["diagnosticFacts"] in flags and
          "--dependency-facts="+first["dependencyFacts"] in flags and
          not Path(first["object"]).exists() and not Path(first["dependencyFacts"]).exists(),
          "not an actual refused Strict production command")
    diag = json.loads(physical(first["diagnosticFacts"], digest=first["diagnosticSha256"]))
    safety = physical(first["safetyReport"], digest=first["safetySha256"])
    events = [json.loads(line) for line in safety.splitlines()]
    check(events[0]["kind"] == "policy" and events[0]["mode"] == 1 and
          events[-1]["kind"] == "summary" and events[-1]["accepted"] is diag["accepted"] is False and
          events[-1]["errors"] == diag["diagnosticCount"] == len(events)-2 and
          events[1]["code"] == diag["diagnostics"][0]["code"], "missing Strict rejection")
    first_diag = diag["diagnostics"][0]
    point = first_diag["location"]
    names = sorted((set(baseline_files(baseline)) | set(ADDITIONS)) - REMOVED)
    files = {name:sha(physical(root/relative(name))) for name in names}
    check(not any((root/name).exists() for name in REMOVED) and
          first["sourceSha256"] == files[first["id"].split("/",2)[2]], "stale Strict source")
    return {"stage":"S40strict","observationSha256":STRICT_RECEIPT,"attemptSha256":STRICT_ATTEMPT,
            "planSha256":doc["plan"]["stdoutSha256"], "productionFiles":len(files),
            "productionFilesSha256":sha(encode(files)), "scheduledOrderChanges":moved,
            "planned":attempt["planned"], "attempted":1, "rejected":1, "unattempted":attempt["unattempted"],
            "reused":0, "linked":False, "productAccepted":False, "seedKind":"maintenance-mixed-ordinary",
            "first":{"id":first["id"], "code":first_diag["code"], "diagnostics":diag["diagnosticCount"],
                     "sdkFile":relative(Path(point["file"]).relative_to(attempt["sysroot"]).as_posix()),
                     "line":point["line"],"column":point["column"]}}


STRICT_SHA = "6b7769793aa675836e18839536d8024417acee65cd2e61433ad8a0efd54e433d"

OUTSIDE = {
    "S40blood": {
        "support/cx/fs.cppm":"文件系统模块的句柄导出和全局片段依赖。",
        "support/cx/gpui/clipboard_x11.cpp":"X11 剪贴板改用有界 poll 等待。",
        "support/cx/gpui/text_document_edits.cpp":"显式引入 tuple。",
        "support/cx/gpui/window_x11.cpp":"用类型匹配的释放器归还 X11 资源。",
        "support/cx/ipc/async_message_stream.cpp":"异步消息流关闭、并发及取消处理。",
        "support/cx/tensor/linalg.cpp":"显式引入 algorithm。",
    },
    "S40header": {
        "support/cx/http/range_file.hpp":"范围响应成功路径取出值，保留既有错误转换。",
        "support/cx/trace.hpp":"区分常量求值和运行时分支。",
    },
    "S40strict": {},
}


def git(repo, *args):
    return subprocess.check_output(["git", "--no-replace-objects", "-C", str(repo), *args])


def files_at(repo, revision, manifests):
    entries = git(repo, "ls-tree","-rz",revision,"--","src","support","schema","third_party/include",
                  "examples/core-next/compat","cx.toml",*manifests)
    result = {}
    for row in entries.split(b"\0"):
        if not row:
            continue
        meta, name = row.decode("utf-8").split("\t")
        mode, kind, oid = meta.split()
        check(kind == "blob" and mode in {"100644","100755"}, "unexpected Git entry " + name)
        result[name] = oid
    return result


class Blobs:
    """Read each distinct version once. Only changed headers and controls need the text."""
    def __init__(self, repo, retain):
        self.reader = subprocess.Popen(["git","--no-replace-objects","-C",str(repo),"cat-file","--batch"],
                                       stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        self.retain = retain
        self.digests = {}
        self.data = {}

    def image(self, entries, wanted):
        result = {}
        for name in sorted(wanted):
            if name not in entries:
                continue
            oid = entries[name]
            if oid not in self.digests or (name in self.retain and oid not in self.data):
                self.reader.stdin.write((oid+"\n").encode("ascii"))
                self.reader.stdin.flush()
                key, kind, size = self.reader.stdout.readline().split()
                size = int(size)
                check(key.decode() == oid and kind == b"blob" and size <= 16 << 20, "unexpected blob")
                raw = self.reader.stdout.read(size)
                check(len(raw) == size and self.reader.stdout.read(1) == b"\n", "incomplete blob")
                self.digests[oid] = sha(raw)
                if name in self.retain:
                    self.data[oid] = raw
            result[name] = self.digests[oid]
        return result

    def close(self):
        self.reader.stdin.close()
        self.reader.stdout.close()
        check(self.reader.wait() == 0, "could not read historical Git inputs")


def source_path(unit):
    return unit["id"].split("/",2)[2]


def check_manifests(baseline, texts):
    units = baseline["actions"]
    for pkg in baseline["packages"]:
        name = pkg["name"]
        manifest = tomllib.loads(texts[pkg["manifest"]].decode())
        # The platform overlay replaces the base native.sources list.
        native = {**manifest["native"], **manifest.get("target",{}).get("linux",{}).get("native",{})}
        rows = [u for u in units if u["id"].split("/",2)[1] == name]
        check(manifest["package"]["name"] == name and manifest["package"]["cpp"] == 29 and
              native["kind"] == ("app" if name == "cx" else "static") and
              len(rows) == pkg["count"] and native["sources"] == [source_path(u) for u in rows],
              "ordered package sources changed: " + name)
        check(set(native.get("module-interfaces",{})) == {source_path(u) for u in rows if "module" in u},
              "module declarations changed: " + name)


def declarations(row, text):
    # These 20 interfaces have explicit, single-line declarations. This is
    # a spelling check against the W facts and the final P1689 scans only.
    mod = row["module"]
    lines = [line.strip() for line in text.decode().splitlines()]
    check([s for s in lines if s.startswith("export module ")] == ["export module "+mod["name"]+";"] and
          [s for s in lines if s.startswith(("import ","export import "))] ==
          [("export " if e["reexport"] else "") + "import " + e["name"] + ";" for e in mod["imports"]],
          "review changed module declaration " + row["id"])


def delta(stage, previous, current, old_tree, new_tree, units, uses):
    changed = {n for n in set(previous)|set(current) if previous.get(n) != current.get(n)}
    reviewed = {}
    for reason, paths in NOTES[stage]:
        for name in paths.split():
            check(name not in reviewed and reason, "repeated or empty change description")
            reviewed[name] = reason
    check(changed == set(reviewed), "review production delta " + repr(sorted(changed ^ set(reviewed))))
    extra = {n for n in set(old_tree)|set(new_tree) if old_tree.get(n) != new_tree.get(n)} - changed
    check(extra == set(OUTSIDE[stage]), "review outside-W changes " + repr(sorted(extra ^ set(OUTSIDE[stage]))))
    direct = [u["id"] for u in units if source_path(u) in changed]
    result = []
    for name in sorted(changed):
        keys = [u["id"] for u in units if source_path(u) == name]
        item = {"path":name, "before":previous.get(name), "after":current.get(name),
                "actionIds":keys, "wConsumers":len(uses.get(name, [])), "reason":reviewed[name]}
        if name in ADDITIONS and name not in previous:
            item["introducedBy"] = ADDITIONS[name]
        result.append(item)
    affected = {aid for path in changed for aid in uses.get(path, ())}
    return {"changedActions":len(direct), "changedSources":sum(bool(item["actionIds"]) for item in result),
            "changedWInputConsumers":len(affected), "addedInputs":len(set(current)-set(previous)),
            "removedInputs":len(set(previous)-set(current)), "changes":result, "outsideW":OUTSIDE[stage]}


def immutable(data, expected):
    check(sha(encode(data)+b"\n") == expected, "changed frozen evidence projection")


def compare(repo, baseline, strict):
    immutable(baseline, BASELINE_SHA)
    immutable(strict, STRICT_SHA)
    units = baseline["actions"]
    manifests = [item["manifest"] for item in baseline["packages"]]
    original = baseline_files(baseline)
    paths = set(original) | set(ADDITIONS)
    uses = {}
    for row in units:
        for index in row["inputIds"]:
            uses.setdefault(baseline["inputs"][index]["path"],set()).add(row["id"])
    counts = Counter(map(source_path,units))
    modules = [row for row in units if "module" in row]
    keep = set(manifests) | set(ADDITIONS.values()) | {source_path(row) for row in modules}
    stages, previous, tree = [], None, {}
    blobs = Blobs(repo, keep)
    try:
        for stage, revision in STAGES:
            if stages:
                git(repo, "merge-base","--is-ancestor",stages[-1]["revision"],revision)
            current_tree = files_at(repo, revision, manifests)
            image = blobs.image(current_tree,paths)
            texts = {name:blobs.data[current_tree[name]] for name in keep if name in current_tree}
            check_manifests(baseline,texts)
            for row in modules:
                declarations(row,texts[source_path(row)])
            for name, caller in ADDITIONS.items():
                if name in image:
                    include = '#include "' + Path(name).name + '"'
                    check(include in texts[caller].decode().splitlines(), "review include site for " + name)
            check({k:image[k] for k in [*manifests,"cx.toml"]} == {k:original[k] for k in [*manifests,"cx.toml"]},
                  "workspace or selected package context changed")
            digest = sha(encode(image))
            stage_data = {"stage":stage, "revision":revision, "productionFiles":len(image),
                          "productionFilesSha256":digest, "sourceActionsSha256":sha(encode(
                              [[u["id"],image[source_path(u)]] for u in units])),
                          "changedActionsFromW":sum(image[source_path(u)] != original[source_path(u)] for u in units)}
            if previous is None:
                check(image == original, "W opened inputs differ from the S40 source release")
            else:
                stage_data.update(delta(stage,previous,image,tree,current_tree,units,uses))
            stages.append(stage_data)
            tree, previous = current_tree, image
    finally:
        blobs.close()
    check(set(previous) == paths - REMOVED and len(previous) == strict["productionFiles"] and
          digest == strict["productionFilesSha256"], "Strict workspace differs from reviewed Git bytes")
    return {"schema":"cx.s40strict-production-inventory.v1", "baselineSha256":BASELINE_SHA,
            "strictSnapshotSha256":STRICT_SHA,"strictSnapshot":strict, "snapshots":stages,
            "scope":{"packages":len(manifests),"actions":len(units),"uniqueSources":len(counts),
                     "providers":len(modules), "imports":sum(len(m["module"]["imports"]) for m in modules),
                     "sharedSources":sum(i>1 for i in counts.values()), "observedProjectInputs":len(uses),
                     "projectInputUses":sum(map(len,uses.values())), "actionIdsSha256":sha(encode(
                         [r["id"] for r in units]))}, "grantsReuse":False, "strictProductAccepted":False}


def inputs_wire(baseline, strict):
    """Keep reviewable public rows. Raw argv, roots and compiler output stay private."""
    immutable(baseline, BASELINE_SHA)
    immutable(strict, STRICT_SHA)
    body = []
    for key, value in sorted(baseline.items()):
        if key in ("packages", "actions", "inputs"):
            data = b"[\n" + b",\n".join(encode(item) for item in value) + b"\n]"
        else:
            data = encode(value)
        body.append(encode(key) + b":" + data)
    return b'{"baseline":{\n' + b",\n".join(body) + b'\n},"strict":' + encode(strict) + b"}\n"


def check_current(repo, baseline, strict):
    """Optional live comparison. The historical check works independently of HEAD."""
    names = sorted((set(baseline_files(baseline)) | set(ADDITIONS)) - REMOVED)
    manifests = [i["manifest"] for i in baseline["packages"]]
    head = git(repo,"rev-parse","HEAD").decode().strip()
    git(repo,"merge-base","--is-ancestor",STAGES[-1][1],head)
    old = files_at(repo,STAGES[-1][1],manifests)
    now = files_at(repo,head,manifests)
    diff = sorted(k for k in set(old)|set(now) if old.get(k) != now.get(k))
    check(not diff, "review newer production tree: " + repr(diff[:8]))
    files = {key:sha(physical(repo/key)) for key in names}
    check(sha(encode(files)) == strict["productionFilesSha256"] and
          not any((repo/n).exists() for n in REMOVED), "workspace differs from the frozen inputs")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    sub = p.add_subparsers(dest="mode", required=True)
    live = sub.add_parser("capture", help="Read the original Linux inputs and emit the public snapshot to stdout")
    live.add_argument("--ordinary", type=Path, required=True)
    live.add_argument("--strict", type=Path, required=True)
    for command in ("report", "verify"):
        child = sub.add_parser(command)
        child.add_argument("--repo", type=Path, default=Path.cwd())
        child.add_argument("--inputs", type=Path)
        if command == "verify":
            child.add_argument("--report", type=Path)
            child.add_argument("--check-current",action="store_true")
    args = p.parse_args()
    if args.mode == "capture":
        baseline = capture(args.ordinary)
        sys.stdout.buffer.write(inputs_wire(baseline, strict_snapshot(baseline, args.strict)))
        return
    repo = args.repo.resolve(strict=True)
    drafts = repo / "docs/drafts"
    raw = physical(args.inputs or drafts/"s40strict-cx-g0-inputs.json")
    data = json.loads(raw)
    baseline, strict = data["baseline"], data["strict"]
    check(raw == inputs_wire(baseline,strict), "noncanonical inventory projection")
    report = compare(repo,baseline,strict)
    encoded = (json.dumps(report,indent=2,sort_keys=True,ensure_ascii=False,allow_nan=False)+"\n").encode()
    if args.mode == "report":
        sys.stdout.buffer.write(encoded)
        return
    check(physical(args.report or drafts/"s40strict-cx-g0.json") == encoded, "report differs from reviewed sources")
    if args.check_current:
        check_current(repo,baseline,strict)
    print(json.dumps({"inventoryVerified":True, "currentCompared":args.check_current,
                      "strictProductAccepted":False, "reportSha256":sha(encoded), **report["scope"]},sort_keys=True))


if __name__ == "__main__":
    try:
        main()
    except (KeyError, ValueError, TypeError, OSError, subprocess.SubprocessError) as exc:
        sys.exit("S40strict inventory refused: "+str(exc))
