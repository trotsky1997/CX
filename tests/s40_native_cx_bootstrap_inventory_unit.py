#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Unit checks for honest declared-source inventory, never a bootstrap witness."""
from pathlib import Path
import json
import hashlib
import re
import tempfile
import unittest
from unittest.mock import patch
import tomllib

from s40_native_cx_bootstrap_attempt import (build_command, plan_inventory, root_inventory, source_rows,
                                              project_include_arguments)
from s40_native_cx_self_use import (artifacts, measured_work, temporary_source, read_units, RevisionAudit,
                                    rollback_snapshot, write_revision)
from native_bootstrap_evidence import (EvidenceError, cx_abi, cx_auxiliary_jobs, native_library_order,
                                       published_path, trace_summary, traced_processes)


class InventoryTests(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory()
        self.source=Path(self.tmp.name).resolve()
        (self.source/"packages/cx").mkdir(parents=True)
        (self.source/"src").mkdir()
        (self.source/"src/main.cpp").write_text("// identity fixture only\n")
        (self.source/"packages/cx/cx.toml").write_text('[package]\ncpp=29\n'
            '[requires]\nreflection=true\n[native]\nmodules=true\nsources=["src/main.cpp"]\n')
    def tearDown(self):self.tmp.cleanup()
    def selected(self,sources):
        return {"format":"cx-plan/1","status":"planned","target":"linux-x64",
                "roots":["cx"],"order":["cx"],"packages":{"cx":{"path":"packages/cx",
                    "role":"target","registry":None,"config":{"cpp":29,"requires":{"reflection":True},
                    "native":{"sources":sources,"modules":True}}}}}
    def test_fallback_is_not_complete(self):
        actual=root_inventory(self.source)
        self.assertEqual(actual["kind"],"authored-root-manifest-only")
        self.assertFalse(actual["complete"])
        self.assertEqual(actual["actions"][0]["source"],str(self.source/"src/main.cpp"))

    def test_bootstrap_selection_is_explicit(self):
        ordinary=build_command("cx","S40",2)
        strict=build_command("cx","S40strict",1)
        self.assertEqual(ordinary[ordinary.index("--mode")+1],"ordinary-native")
        self.assertEqual(ordinary[ordinary.index("--bootstrap-stage")+1],"S40")
        self.assertIn("--diagnostic-facts",ordinary)
        self.assertIn("--rebuild",ordinary)
        self.assertEqual(strict,["cx","build","--package","cx","--offline","--json","-j","1",
                                 "--mode","compile","--bootstrap-stage","S40strict","--compiler","cxc",
                                 "--compile-device","cpu","--rebuild","--diagnostic-facts"])
        self.assertEqual(strict,build_command("cx","S40strict",1,rebuild=False))
        with self.assertRaises(ValueError):build_command("cx","strict",1)

    def test_incremental_commands_and_work(self):
        cold=build_command("cx","S40",2)
        warm=build_command("cx","S40",2,rebuild=False)
        self.assertEqual(warm,[a for a in cold if a not in ("--rebuild","--diagnostic-facts")])
        report={"incremental":{"schema":"cx-native-incremental/1","scope":"ordinary-native",
                "compilerActions":2,"compiledUnits":2,"reusedUnits":3,"archiveActions":0,
                "linkActions":0,"reusedLink":True,"receiptSaved":True},
                "compiled":2,"cached":3,"status":"reused","nativeSchedule":{"status":"succeeded"}}
        measured_work(report,5,2,0,False)
        for counters in [(4,2,0,False),(5,3,0,False),(5,2,1,False),(5,2,0,True)]:
            with self.assertRaises(EvidenceError):measured_work(report,*counters)
        report["incremental"]["receiptSaved"]=False
        with self.assertRaises(EvidenceError):measured_work(report,5,2,0,False)

    def test_disposable_source_restoration(self):
        path=self.source/"src/main.cpp"
        original=path.read_bytes()
        inode=path.stat().st_ino
        with self.assertRaises(InterruptedError):
            with temporary_source(self.source,"src/main.cpp",lambda b:b+b"\n#error halt"):
                self.assertNotEqual(path.read_bytes(),original)
                raise InterruptedError()
        self.assertEqual(path.read_bytes(),original)
        self.assertEqual(path.stat().st_ino,inode)
        (self.source/".git").mkdir()
        with self.assertRaises(EvidenceError):
            with temporary_source(self.source,"src/main.cpp",lambda b:b+b" "):pass

    def test_first_write_failure_preserves_source_and_inode(self):
        path=self.source/"src/main.cpp"
        original=path.read_bytes()
        inode=path.stat().st_ino
        for total in (0, 4, len(original)+5):
            def interrupted(stream, data):
                if data==original:
                    return write_revision(stream,data)
                stream.seek(0)
                stream.write(data[:total])
                raise OSError("interrupted test write")
            with self.subTest(total=total),patch("s40_native_cx_self_use.write_revision",interrupted):
                with self.assertRaisesRegex(OSError,"interrupted test write"):
                    with temporary_source(self.source,"src/main.cpp",lambda b:b"#error temporary\n"+b):
                        self.fail("failed edit reached build")
                self.assertEqual(path.read_bytes(),original)
                self.assertEqual(path.stat().st_ino,inode)

    def test_refuse_replacement_even_with_identical_bytes(self):
        source=self.source/"src/main.cpp"
        with self.assertRaises(EvidenceError):
            with temporary_source(self.source,"src/main.cpp",lambda b:b"changed"):
                other=self.source/"other"
                other.write_bytes(source.read_bytes())
                other.replace(source)
        self.assertEqual(source.read_bytes(),b"changed")
        with self.assertRaises(EvidenceError):
            with temporary_source(self.source,"src/main.cpp",lambda b:b"another"):
                source.write_bytes(b"concurrent")
        self.assertEqual(source.read_bytes(),b"concurrent")

    def test_replay_reads_pre_failure_generation_and_cache_copy(self):
        generation=self.source/".cx/native-dag/old"
        generation.mkdir(parents=True)
        obj=generation/"unit.o"
        obj.write_bytes(b"before")
        cache=self.source/".cx/native-incremental/entry.json"
        cache.parent.mkdir()
        cache.write_text("{}")
        receipts=self.source/"receipts"
        receipts.mkdir()
        state=artifacts(self.source)
        rollback_snapshot(self.source,receipts,state,replay=False)
        obj.write_bytes(b"alterd")
        self.assertNotEqual(artifacts(self.source),state)
        with self.assertRaises(EvidenceError):
            rollback_snapshot(self.source,receipts,state,replay=True)
        obj.write_bytes(b"before")
        self.assertEqual(artifacts(self.source),state)
        # Later successful builds replace the mutable cache and publish more
        # generations. Their existence cannot invalidate a prior snapshot.
        cache.write_text('{"revision":2}')
        (generation.parent/"new").mkdir()
        rollback_snapshot(self.source,receipts,state,replay=True)
        (receipts/"rollback-cache"/cache.name).write_text("[]")
        with self.assertRaises(EvidenceError):
            rollback_snapshot(self.source,receipts,state,replay=True)

    def test_cache_or_pending_product_changes_detected(self):
        case=self.source/".cx/native-incremental"
        case.mkdir(parents=True)
        dag=self.source/".cx/native-dag"
        dag.mkdir()
        with self.assertRaises(EvidenceError):artifacts(self.source)
        cache=case/"entry.json"
        cache.write_text("{}")
        before=artifacts(self.source)
        cache.write_text("[]")
        self.assertNotEqual(before,artifacts(self.source))
        (dag/".pending-01").mkdir()
        with self.assertRaises(EvidenceError):artifacts(self.source)

    def test_revision_replay_requires_original_inode_and_exact_recorded_bytes(self):
        source=self.source/"src/main.cpp"
        revision=self.source/"main-changed.cpp"
        with temporary_source(self.source,"src/main.cpp",lambda b:b+b"\n#error actual"):
            data=source.read_bytes()
            revision.write_bytes(data)
            status=source.stat()
            row={"path":str(source),"bytes":len(data),"device":status.st_dev,"inode":status.st_ino,
                 "sha256":hashlib.sha256(data).hexdigest()}
        audit=RevisionAudit([self.source],{source:revision})
        self.assertNotEqual(source.read_bytes(),data)
        self.assertEqual(audit.check(row),(status.st_dev,status.st_ino))
        for field in ("device","inode","bytes"):
            with self.assertRaises(EvidenceError):audit.check(dict(row,**{field:row[field]+1}))
        revision.write_bytes(b"?"*len(data))
        with self.assertRaises(EvidenceError):audit.check(row)

    def test_shared_source_is_a_distinct_action_in_each_package(self):
        units=[{"source":"/CX/model.cpp","package":p} for p in ["cx","cx-model"]]
        self.assertEqual(len(read_units({"units":units})),2)
        with self.assertRaises(EvidenceError):read_units({"units":units+units[:1]})

    def test_trace_keeps_pid_argv_and_exit(self):
        driver=self.source/"cxc"
        seed=self.source/"cx"
        lines=[
            f'10 execve("{seed}", ["{seed}", "build"], 0x1000 /* 2 vars */) = 0',
            f'11 execve("{driver}", ["{driver}", "-c", "x y.cpp"], 0x2000 <unfinished ...>',
            '10 connect(4, {sa_family=AF_UNIX, sun_path="/socket"}, 16) = -1 ENOENT',
            '11 <... execve resumed>) = 0',
            '11 +++ exited with 1 +++',
            '10 +++ exited with 1 +++']
        trace=self.source/"build.trace"
        trace.write_text("\n".join(lines))
        result,compiles,links=trace_summary(trace,[str(seed),"build"],self.source,driver)
        self.assertEqual(result["tracedExitCode"],1)
        self.assertEqual((result["nativeCompiles"],len(links)),(1,0))
        self.assertEqual(compiles[0]["argv"],[str(driver),"-c","x y.cpp"])
        self.assertEqual(compiles[0]["exitCode"],1)
        self.assertFalse(result["externalConnectAttempts"])
        trace.write_text("\n".join(lines[:-1]+['10 connect(7, {sa_family=AF_INET6}, 8) = -1',lines[-1]]))
        self.assertTrue(trace_summary(trace,[str(seed),"build"],self.source,driver)[0]["externalConnectAttempts"])
        for bad in (lines[1],lines[3],lines[0].replace('"build"',"..."),
                    lines[0].replace("execve(","execveat(")):
            with self.assertRaises(EvidenceError):
                traced_processes(bad)

    def test_only_successful_selected_sdk_queries_are_auxiliary(self):
        driver=self.source/"sdk"/"bin"/"cxc"
        seed=self.source/"cx"
        trace=self.source/"query.trace"
        query=[str(driver),"sdk","inspect","--root",str(driver.parent.parent),
               "--target","linux-x64","--json","--component","freestanding-runtime"]
        for argv,status,ok in ((query,0,True),(query,1,False),(query[:-1]+["system"],0,False),
                               ([str(driver),"--version","other.cpp"],0,False)):
            trace.write_text("\n".join([
                f'1 execve("{seed}", ["{seed}", "build"], 0x1000 /* 2 vars */) = 0',
                f'2 execve("{driver}", {json.dumps(argv)}, 0x2000 /* 2 vars */) = 0',
                f'2 +++ exited with {status} +++','1 +++ exited with 0 +++']))
            summary,objects,links=trace_summary(trace,[str(seed),"build"],self.source,driver)
            self.assertFalse(objects or links)
            self.assertEqual(bool(summary["driverQueries"]),ok)
            self.assertEqual(bool(summary["unexpectedProcesses"]),not ok)

    def test_publish_maps_one_generation_only(self):
        base=self.source/"native-dag"
        committed=base/"generation-1"
        committed.mkdir(parents=True)
        stage=base/".pending-generation-1"
        row={"stagedObject":str(stage/"pkg.o"),"object":str(committed/"pkg.o")}
        self.assertEqual(published_path(row,stage/"diag.json"),committed/"diag.json")
        link={"stagedOutput":str(stage/"cx.pending"),"output":str(committed/"cx")}
        self.assertEqual(published_path(link,stage/"cx.pending"),committed/"cx")
        for invalid in (base/".pending-other"/"diag.json",stage/"sub"/"diag.json",stage/".."/"diag.json"):
            with self.assertRaises(EvidenceError):
                published_path(row,invalid)
        with self.assertRaises(EvidenceError):
            published_path(dict(row,stagedObject=str(stage/"another.o")),stage/"pkg.o")
        stage.mkdir()
        with self.assertRaises(EvidenceError):
            published_path(row,stage/"pkg.o")

    def test_abi_selects_target_libraries_and_rejects_unselected_names(self):
        plan=self.selected(["src/main.cpp"])
        native=plan["packages"]["cx"]["config"]["native"]
        native["link"]=["-lyaml","-pthread","-lrt","-lyaml"]
        native["target"]={"linux-x64":{"link":["-lcrypto"]},"windows-x64":{"link":["-lother"]}}
        descriptor=self.source/"abi.json"
        libraries={k:str(self.source/k) for k in ("c","crypto","yaml")}
        for name in libraries.values():Path(name).touch()
        doc={"schema":"cx.native-linux-abi.v1","target":"linux-x64","runtimeDirectory":str(self.source),
             "includeDirectories":[str(self.source/"src")],"libraries":libraries}
        descriptor.write_text(json.dumps(doc))
        self.assertEqual(cx_abi(descriptor,plan)[2],[libraries[k] for k in ("yaml","crypto","c")])
        for bad in (dict(doc,target="linux-arm64"),dict(doc,libraries={"c":libraries["c"]}),
                    dict(doc,libraries=dict(libraries,other=libraries["crypto"])),
                    dict(doc,includeDirectories=["/"])):
            descriptor.write_text(json.dumps(bad))
            with self.assertRaises(EvidenceError):
                cx_abi(descriptor,plan)

    def test_repeated_link_order_repeats_only_the_transitive_closure(self):
        def package(deps):
            return {"dependencies":deps,"config":{"native":{"kind":"static"}}}
        graph={"packages":{"cx":package(["a","b"]), "a":package(["shared"]),
                           "b":package(["shared"]),"shared":package([])}}
        root=graph["packages"]["cx"]["config"]["native"]
        root["linkOrder"]=["b","a","b"]
        self.assertEqual(native_library_order(graph),["b","a","shared","b","shared"])
        root["linkOrder"]=["a"]
        with self.assertRaises(EvidenceError):native_library_order(graph)
        root["linkOrder"]=["a","b"]
        graph["packages"]["shared"]["dependencies"]=["a"]
        with self.assertRaises(EvidenceError):native_library_order(graph)

    def test_auxiliary_probe_and_scan_are_not_product_jobs(self):
        sdk=self.source/"sdk"
        producer=sdk/"bin/cxc"
        driver=str(producer)
        scope=str(self.source/("cx-"+"a"*24))
        source=str(self.source/"unit.cppm")
        attempts=[{"argv":["--module-ordinary"],"source":source}]
        common=["--backend=native","--target=linux","--compile-device=cpu",
                "--sysroot="+str(sdk/"sysroot"),"--sdk-component=freestanding-runtime",
                "-ffreestanding","-nostdinc","-nostdinc++"]
        compile=[driver,"-std=c++26","-Werror","-fdiagnostics-color=never",*common,
                 "-freflection","-c","main.cpp","-o","main.o","-MD","-MF","trial.d","-MT","main.o"]
        link=[driver,"main.o","-o","run",*common,"--linker=cxclinker","-std=c++26"]
        scan=[driver,*common,"-E","-fmodules-ts","-fdeps-format=cxc-p1689r5",
              "-fdeps-target="+"f"*64+".o","-x","c++",source]
        seed=str(self.source/"cx")
        lines=[f'10 execve("{seed}", ["{seed}", "build"], 0x0) = 0']
        for pid,args in enumerate((compile,link,[scope+"/run"],scan),11):
            if pid<=13:lines.append(f'{pid} chdir("{scope}") = 0')
            lines.extend([f'{pid} execve("{args[0]}", {json.dumps(args)}, 0x10) = 0',
                          f"{pid} +++ exited with 0 +++"])
        lines.append("10 +++ exited with 0 +++")
        path=self.source/"trace"
        path.write_text("\n".join(lines))
        summary,jobs,links=trace_summary(path,[seed,"build"],self.source,producer)
        self.assertFalse(jobs or links or summary["unexpectedProcesses"])
        self.assertEqual(len(summary["catalogProbes"]),1)
        self.assertEqual(len(summary["moduleScans"]),1)
        cx_auxiliary_jobs(summary,producer,attempts)
        with self.assertRaises(EvidenceError):
            cx_auxiliary_jobs(dict(summary,moduleScans=[]),producer,attempts)
        steps=summary["catalogProbes"][scope]
        steps[-1]["exitCode"]=1
        with self.assertRaises(EvidenceError):cx_auxiliary_jobs(summary,producer,attempts)
        steps[-1]["exitCode"]=0
        steps[0]["argv"].remove("-freflection")
        steps[0]["argv"].append("--strict")
        with self.assertRaises(EvidenceError):cx_auxiliary_jobs(summary,producer,attempts)
    def test_real_plan_declaration_identity(self):
        actual=plan_inventory(self.source,self.selected(["src/main.cpp"]))
        self.assertEqual(actual["kind"],"canonical-cx-package-plan")
        self.assertTrue(actual["complete"])
        self.assertEqual(actual["actions"][0]["id"],"tu/cx/src/main.cpp")
        self.assertTrue(actual["packages"]["cx"]["requires"]["reflection"])
        self.assertTrue(actual["packages"]["cx"]["modules"])
    def test_missing_or_ambiguous_plan_is_not_complete(self):
        plan=self.selected(["src/main.cpp","src/missing.cpp"])
        self.assertFalse(plan_inventory(self.source,plan)["complete"])
        self.assertFalse(plan_inventory(self.source,self.selected(["src/main.cpp","src/main.cpp"]))["complete"])
        plan["order"]=["cx","cx"]
        self.assertEqual(plan_inventory(self.source,plan)["kind"],"authored-root-manifest-only")
    def test_outside_source_refused(self):
        with self.assertRaises(ValueError):
            source_rows(self.source,"cx",{"native":{"sources":["../outside.cpp"]}})
    def test_include_provenance_and_no_reclassification_by_runner(self):
        vendor=self.source/"third_party/include";vendor.mkdir(parents=True)
        self.assertEqual(project_include_arguments(self.source,{"includes":["third_party/include"]}),["-I",vendor])
        self.assertEqual(project_include_arguments(self.source,{"system-includes":["third_party/include"]}),["-isystem",vendor])
        for rel in ("/usr/include","../outside","third_party/../src"):
            with self.assertRaises(ValueError):
                project_include_arguments(self.source,{"includes":[rel]})
        (self.source/"alias").symlink_to(vendor)
        with self.assertRaises(ValueError):
            project_include_arguments(self.source,{"includes":["alias"]})
    def test_actual_authored_vendored_classification(self):
        source=Path(__file__).resolve().parents[1]
        for package,count in (("cx",641),("cx-analyzer",36)):
            with (source/"packages"/package/"cx.toml").open("rb") as f:
                manifest=tomllib.load(f)
            native=manifest["native"];common=native["common"]
            args=project_include_arguments(source,common)
            vendor=source/"third_party/include"
            self.assertIn(vendor,args)
            self.assertEqual(args[args.index(vendor)-1],"-I")
            self.assertNotIn("third_party/include",common.get("system-includes",[]))
            self.assertEqual(manifest["package"]["cpp"],29)
            self.assertEqual(len(native["sources"]),count)
            if package=="cx":
                declared=root_inventory(source)
                self.assertFalse(declared["complete"])
                self.assertTrue(all(item["present"] for item in declared["actions"]))
                self.assertEqual(len({item["id"] for item in declared["actions"]}),count)
                self.assertEqual(len(manifest["dependencies"]),9)
                self.assertTrue(native["modules"])
                self.assertTrue(manifest["requires"]["reflection"] and manifest["requires"]["contracts"])
                self.assertEqual(len(manifest["requires"]["proposals"]),4)

    def test_product_includes_the_formal_implementation(self):
        source=Path(__file__).resolve().parents[1]
        cmake=(source/"CMakeLists.txt").read_text()
        private=re.findall(r"target_sources\(cx\s+PRIVATE\s+([^)]*)\)",cmake,re.S)
        every=set(re.findall(r"src/formal_\w+\.cpp\b","\n".join(private)))
        expected={"src/formal_"+name+".cpp" for name in (
            "arguments","command","evidence","report_json","historical_receipt","view","inventory")}
        self.assertEqual(every,expected)
        actual=[entry["source"] for entry in root_inventory(source)["actions"]]
        for path in every:
            self.assertEqual(actual.count(str(source/path)),1)

    def test_native_providers_follow_their_consumers(self):
        source=Path(__file__).resolve().parents[1]
        for package in ("cx","cx-editor-runtime","cx-native-manifest-overlay-test"):
            cfg=tomllib.loads((source/"packages"/package/"cx.toml").read_text())
            units=cfg["native"]["sources"]
            expected=["toml", "manifest", "manifest_parse", "manifest_locations",
                      "cxfmt", "cxfmt_toml", "project_machine",
                      "text_primitives", "system_primitives", "path_conversion",
                      "native_toml_source", "native_toml_lexer", "native_toml_scalar", "native_toml_tree",
                      "native_toml_parser_internal", "native_toml_value", "native_toml_parser"]
            if package!="cx-native-manifest-overlay-test":
                expected+=["config", "arguments", "programs", "codec", "digest", "content_hash", "output",
                           "project", "feature_catalog", "features", "system", "config_patterns",
                           "native_patterns", "workspace_patterns", "diagnostic_patterns", "pattern_diagnostics",
                           "config_conditional", "config_pattern_conditions", "developer", "strict", "diagnostic_rules", "diagnostic_safety", "compiler_messages"]
            for provider in ("linear_compile", "linear_execute"):
                with self.subTest(package=package,provider=provider):
                    self.assertEqual(units.count("support/cx/regex/"+provider+".cpp"),1)
            for name in expected:
                with self.subTest(package=package,provider=name):
                    self.assertEqual(units.count("src/"+name+".cpp"),1)

if __name__=="__main__":unittest.main()
