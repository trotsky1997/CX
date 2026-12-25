#!/usr/bin/env python3
"""Real native CX test adapter invoking the checkout's actual registry runner."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


class RegisteredRunnerCLI(unittest.TestCase):
    def test_real_registry_selection_and_conservative_affected(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-runner-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            shutil.copyfile(checkout/"examples/cx-test-native/units.cpp",root/"units.cpp")
            # Actual runner closure matches the normal focused native runner member.
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            manifest=f"""[package]
name="registered-demo"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
name="passes"
repeat=1
"""
            (root/"cx.toml").write_text(manifest)
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                return json.loads(result.stdout)
            listed=call("test","--list")
            target=listed["cases"]["registered-demo/unit"]
            self.assertEqual(target["kind"],"runner-target")
            self.assertIn("no test executable was run",target["discovery"])
            self.assertNotIn("unitRunners",listed)
            self.assertFalse((root/".cx/native").exists())
            call("lock","--dev")
            lock=(root/"cx.lock").read_bytes()
            def actual(*flags,status=0):
                report=call("test","--locked","-j2",*flags,status=status)
                runner=report["unitRunners"]["registered-demo/unit"]
                return report,runner
            first,runner=actual()
            key="registered-demo/unit/arithmetic/passes"
            self.assertEqual(set(first["cases"]),{key})
            self.assertEqual((first["passed"],first["failed"],first["skipped"]),(1,0,0))
            self.assertEqual(runner["problem"],"")
            repeated,runner=actual("--affected","--tag","fast","--repeat","2")
            self.assertEqual((repeated["passed"],repeated["failed"],repeated["skipped"]),(1,0,0))
            self.assertEqual(runner["report"]["passed"],2)
            self.assertEqual([row["repetition"] for row in repeated["cases"][key]["repetitions"]],[0,1])
            self.assertTrue(all(row["setup_completed"] and row["teardown_completed"] for row in repeated["cases"][key]["repetitions"]))
            self.assertIn("rerun",str(repeated["selection"]))
            fail,runner=actual("--filter","fails",status=1)
            self.assertEqual(fail["failed"],1)
            self.assertTrue(any(event["kind"]=="assertion" and not event["passed"]
                                for event in runner["report"]["tests"][0]["events"]))
            skipped,runner=actual("--case","registered-demo/unit/arithmetic/skips")
            self.assertEqual((skipped["passed"],skipped["failed"],skipped["skipped"]),(0,0,1))
            self.assertEqual(set(skipped["cases"]),{"registered-demo/unit/arithmetic/skips"})
            budget,runner=actual("--tag","fast","--repeat","2","--max-invocations","1",status=1)
            self.assertNotEqual(runner["exitCode"],0)
            self.assertEqual(runner["exitCode"],2)
            self.assertIn("selected test invocations exceed the configured limit",runner["problem"])
            self.assertEqual(runner["report"]["tests"],[])
            self.assertEqual((root/"cx.lock").read_bytes(),lock)
            print("configured list no build; real registry pass, affected repeat two, assertion fail, exact skip, invocation budget refused",flush=True)


    def test_multiple_invocations_share_binary_and_isolate_labels(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-invocations-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            shutil.copyfile(checkout/"examples/cx-test-native/units.cpp",root/"units.cpp")
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            (root/"cx.toml").write_text(f"""[package]
name="registered-invocations"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
name="fails"
[[native.tests]]
label="quick"
[native.tests.test-runner]
kind="cx-test"
name="passes"
repeat=2
[[native.tests]]
label="optional"
[native.tests.test-runner]
kind="cx-test"
name="skips"
repeat=1
""")
            def call(*args,status=0):
                p=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,
                                 capture_output=True,text=True,timeout=180)
                self.assertEqual(p.returncode,status,p.stdout+p.stderr)
                return json.loads(p.stdout)
            listed=call("test","--list")
            ids={"registered-invocations/quick","registered-invocations/optional"}
            self.assertEqual(set(listed["cases"]),ids)
            self.assertTrue(all(case["kind"]=="runner-target" for case in listed["cases"].values()))
            call("lock","--dev")
            lock=(root/"cx.lock").read_bytes()
            report=call("test","--locked","-j2")
            self.assertEqual((report["passed"],report["failed"],report["skipped"]),(1,0,1))
            quick="registered-invocations/quick/arithmetic/passes"
            optional="registered-invocations/optional/arithmetic/skips"
            self.assertEqual(set(report["cases"]),{quick,optional})
            runners=report["unitRunners"]
            self.assertEqual(set(runners),ids)
            left,right=runners["registered-invocations/quick"],runners["registered-invocations/optional"]
            self.assertEqual(left["program"],right["program"])
            self.assertEqual(left["report"]["passed"],2)
            self.assertEqual(right["report"]["skipped"],1)
            self.assertEqual(left["invocations"],{"planned":2,"completed":2,"notRun":0,"passed":2,"failed":0,"skipped":0})
            self.assertEqual(right["invocations"],{"planned":1,"completed":1,"notRun":0,"passed":0,"failed":0,"skipped":1})
            self.assertEqual(report["registeredInvocations"],{"runnerTargets":2,"validatedRunnerTargets":2,
                "invalidRunnerTargets":0,"runnerErrors":0,"planned":3,"completed":3,"notRun":0,"passed":2,"failed":0,"skipped":1})
            self.assertEqual([row["repetition"] for row in report["cases"][quick]["repetitions"]],[0,1])
            selected=call("test","--locked","--case",optional,"-j2")
            self.assertEqual(set(selected["cases"]),{optional})
            self.assertEqual(set(selected["unitRunners"]),{"registered-invocations/optional"})
            self.assertEqual((selected["passed"],selected["failed"],selected["skipped"]),(0,0,1))
            self.assertEqual((root/"cx.lock").read_bytes(),lock)
            print("two native invocation labels share real binary; quick pass twice and optional skip once; exact optional ID excludes quick",flush=True)


    def test_no_match_fail_fast_and_unsupported_module_selection(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-edges-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            shutil.copyfile(checkout/"examples/cx-test-native/units.cpp",root/"units.cpp")
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            (root/"cx.toml").write_text(f"""[package]
name="registered-edges"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
repeat=3
fail-fast=true
""")
            def call(*args,status=0):
                p=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,
                                 capture_output=True,text=True,timeout=180)
                self.assertEqual(p.returncode,status,p.stdout+p.stderr)
                return json.loads(p.stdout)
            call("lock","--dev")
            lock=(root/"cx.lock").read_bytes()
            stopped=call("test","--locked","-j2",status=1)
            runner=stopped["unitRunners"]["registered-edges/unit"]
            nested=runner["report"]
            self.assertEqual(runner["exitCode"],1)
            self.assertEqual(runner["problem"],"")
            self.assertEqual((nested["selected"],nested["repeat"]),(3,3))
            self.assertEqual(runner["invocations"],{"planned":9,"completed":1,"notRun":8,"passed":0,"failed":1,"skipped":0})
            self.assertEqual(stopped["registeredInvocations"],{"runnerTargets":1,"validatedRunnerTargets":1,
                "invalidRunnerTargets":0,"runnerErrors":0,"planned":9,"completed":1,"notRun":8,"passed":0,"failed":1,"skipped":0})
            self.assertEqual(len(nested["tests"]),1)
            self.assertEqual([row["status"] for row in nested["tests"]],["failed"])
            self.assertEqual((stopped["passed"],stopped["failed"],stopped["skipped"]),(0,1,0))
            self.assertEqual(set(stopped["cases"]),
                             {"registered-edges/unit/arithmetic/fails"})
            self.assertTrue(all(row["repetition"]==0 for row in nested["tests"]))
            empty=call("test","--locked","--filter","not-a-registered-case","-j2",status=1)
            runner=empty["unitRunners"]["registered-edges/unit"]
            self.assertEqual(runner["exitCode"],2)
            self.assertIn("no tests selected",runner["problem"])
            self.assertEqual(runner["report"]["tests"],[])
            self.assertEqual(runner["report"]["selected"],0)
            self.assertEqual(runner["invocations"],{"planned":0,"completed":0,"notRun":0,"passed":0,"failed":0,"skipped":0})
            self.assertEqual(empty["registeredInvocations"],{"runnerTargets":1,"validatedRunnerTargets":1,
                "invalidRunnerTargets":0,"runnerErrors":1,"planned":0,"completed":0,"notRun":0,"passed":0,"failed":0,"skipped":0})
            self.assertEqual(empty["passed"],0)
            unsupported=call("test","--locked","--module","example.module","-j2",status=1)
            self.assertEqual(unsupported["error"]["code"],"test")
            self.assertIn("requires a CX package with a module import graph",unsupported["error"]["message"])
            self.assertNotIn("unitRunners",unsupported)
            self.assertEqual((root/"cx.lock").read_bytes(),lock)
            print("fail-fast retained actual first failure only from 3x3 planned; empty filter child exit2, no invented cases; module filter rejected",flush=True)


    def test_manifest_timeout_and_cli_override_retain_runner_truth(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-timeout-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <chrono>
#include <iostream>
#include <thread>
CX_TEST("deadline", "completes") {
    std::this_thread::sleep_for(std::chrono::seconds(3));
    CX_CHECK(true);
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            (root/"cx.toml").write_text(f'''[package]
name="registered-timeout"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
timeout=1
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","--dev")
            prefix="registered-timeout/unit"
            failure=call("test","--locked","-j2",status=1)
            child=failure["unitRunners"][prefix]
            self.assertEqual(child["exitCode"],124)
            self.assertIn("did not return one JSON result object",child["problem"])
            self.assertIsNone(child["report"])
            self.assertEqual(child["stdout"],"")
            self.assertEqual(failure["passed"],0)
            self.assertEqual(failure["failed"],1)
            self.assertEqual(set(failure["cases"]),{prefix})
            self.assertEqual(failure["cases"][prefix]["kind"],"runner-error")
            success=call("test","--locked","-j2","--timeout","8")
            child=success["unitRunners"][prefix]
            expected=prefix+"/deadline/completes"
            self.assertEqual(child["exitCode"],0)
            self.assertEqual(child["problem"],"")
            self.assertEqual(success["passed"],1)
            self.assertEqual(set(success["cases"]),{expected})
            self.assertEqual(child["report"]["tests"][0]["status"],"passed")
            print("manifest deadline child exit 124, no fabricated unit outcome; CLI override completed actual case",flush=True)


    def test_actual_mixed_repetitions_aggregate_logical_outcomes(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-mixed-repeat-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
CX_TEST("repeat", "mixed") {
    static int call = 0;
    std::cout << ++call;
    if (call == 1)
        CX_SKIP("first unavailable");
    if (call == 2)
        CX_REQUIRE(false);
    CX_CHECK(true);
}
CX_TEST("repeat", "skip-then-pass") {
    static int call = 0;
    std::cout << ++call;
    if (call == 1)
        CX_SKIP("first unavailable");
    CX_CHECK(true);
}
CX_TEST("repeat", "all-skipped") {
    CX_SKIP("always unavailable");
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            (root/"cx.toml").write_text(f'''[package]
name="registered-mixed-repeat"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
repeat=3
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","--dev")
            report=call("test","--locked","-j2",status=1)
            prefix="registered-mixed-repeat/unit"
            child=report["unitRunners"][prefix]
            self.assertEqual(child["exitCode"],1)
            self.assertEqual(child["problem"],"")
            self.assertEqual((report["passed"],report["failed"],report["skipped"]),(1,1,1))
            nested=child["report"]
            self.assertEqual((nested["selected"],nested["repeat"]),(3,3))
            self.assertEqual((nested["passed"],nested["failed"],nested["skipped"]),(3,1,5))
            self.assertEqual(child["invocations"],{"planned":9,"completed":9,"notRun":0,"passed":3,"failed":1,"skipped":5})
            self.assertEqual(report["registeredInvocations"],{"runnerTargets":1,"validatedRunnerTargets":1,
                "invalidRunnerTargets":0,"runnerErrors":0,"planned":9,"completed":9,"notRun":0,"passed":3,"failed":1,"skipped":5})
            self.assertEqual(len(nested["tests"]),9)
            expected={"mixed":("failed",["skipped","failed","passed"]),
                      "skip-then-pass":("passed",["skipped","passed","passed"]),
                      "all-skipped":("skipped",["skipped","skipped","skipped"])}
            self.assertEqual(set(report["cases"]),{prefix+"/repeat/"+case for case in expected})
            for case,(outcome,statuses) in expected.items():
                row=report["cases"][prefix+"/repeat/"+case]
                self.assertEqual(row["outcome"],outcome)
                parts=row["repetitions"]
                self.assertEqual([p["status"] for p in parts],statuses)
                self.assertEqual([p["repetition"] for p in parts],[0,1,2])
                if case!="all-skipped":
                    self.assertEqual([p["output"]["stdout_bytes"] for p in parts],[[49],[50],[51]])
            mixed=report["cases"][prefix+"/repeat/mixed"]["repetitions"]
            self.assertTrue(any(e["fatal"] and not e["passed"] for e in mixed[1]["events"]))
            print("actual 9 invocations: logical pass/fail/skip 1/1/1, inner 3/1/5, retained repetition bytes and fatal event",flush=True)


    def test_actual_exact_encoded_identity_is_not_decoded_or_collapsed(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-encoded-id-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
CX_TEST("suite/x", "a b%\xC3\xA9") {
    CX_CHECK(true);
}
CX_TEST("suite%2Fx", "a%20b%25%C3%A9") {
    CX_REQUIRE(false);
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            (root/"cx.toml").write_text(f'''[package]
name="registered-encoded-id"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","--dev")
            prefix="registered-encoded-id/unit"
            good="suite%2Fx/a%20b%25%C3%A9"
            bad="suite%252Fx/a%2520b%2525%25C3%25A9"
            for case_id,suite,name,outcome,status in [
                    (good,"suite/x","a b%é","passed",0),
                    (bad,"suite%2Fx","a%20b%25%C3%A9","failed",1)]:
                report=call("test","--locked","--case",prefix+"/"+case_id,"-j2",status=status)
                runner=report["unitRunners"][prefix]
                self.assertEqual(runner["problem"],"")
                self.assertEqual(runner["exitCode"],status)
                arguments=runner["arguments"]
                self.assertEqual(arguments[arguments.index("--id")+1],case_id)
                self.assertEqual(set(report["cases"]),{prefix+"/"+case_id})
                row=report["cases"][prefix+"/"+case_id]
                self.assertEqual(row["unitId"],case_id)
                self.assertEqual(row["outcome"],outcome)
                self.assertEqual((row["info"]["suite"],row["info"]["name"]),(suite,name))
                self.assertEqual(len(row["repetitions"]),1)
            print("exact encoded case IDs distinguish slash/space/percent/UTF8 names from literal percent-looking names",flush=True)


    def test_duplicate_registration_rejects_even_filtered_run_then_repairs(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-duplicate-id-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            source=root/"units.cpp"
            duplicate=r'''CX_TEST("registry", "duplicate") {
    std::ofstream("unexpected.txt") << "duplicate second";
}
'''
            program=r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <fstream>
#include <iostream>
CX_TEST("registry", "duplicate") {
    std::ofstream("unexpected.txt") << "duplicate first";
}
'''+duplicate+r'''CX_TEST("registry", "valid") {
    std::ofstream("ran.txt") << "valid";
    CX_CHECK(true);
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
'''
            source.write_text(program)
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            (root/"cx.toml").write_text(f'''[package]
name="registered-duplicate-id"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
name="valid"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","--dev")
            prefix="registered-duplicate-id/unit"
            rejected=call("test","--locked","-j2",status=1)
            runner=rejected["unitRunners"][prefix]
            self.assertEqual(runner["exitCode"],2)
            self.assertIn("registration issues",runner["problem"])
            nested=runner["report"]
            self.assertEqual(nested["tests"],[])
            self.assertEqual(nested["selected"],0)
            self.assertEqual((nested["passed"],nested["failed"],nested["skipped"]),(0,0,0))
            self.assertEqual(set(rejected["cases"]),{prefix})
            self.assertEqual(rejected["cases"][prefix]["kind"],"runner-error")
            self.assertEqual(len(nested["registration_issues"]),1)
            issue=nested["registration_issues"][0]
            self.assertEqual(issue["info"]["id"],"registry/duplicate")
            self.assertIn("duplicate test id",issue["message"])
            self.assertTrue(issue["info"]["source"]["file"].endswith("units.cpp"))
            self.assertTrue(issue["previous_source"]["file"].endswith("units.cpp"))
            self.assertNotEqual(issue["info"]["source"]["line"],issue["previous_source"]["line"])
            self.assertFalse((root/"unexpected.txt").exists())
            self.assertFalse((root/"ran.txt").exists())
            # Remove exactly the conflicting declaration and run the same selected target.
            source.write_text(program.replace(duplicate,""))
            repaired=call("test","--locked","-j2")
            self.assertEqual(set(repaired["cases"]),{prefix+"/registry/valid"})
            self.assertEqual(repaired["passed"],1)
            self.assertEqual(repaired["unitRunners"][prefix]["report"]["registration_issues"],[])
            self.assertEqual((root/"ran.txt").read_text(),"valid")
            self.assertFalse((root/"unexpected.txt").exists())
            print("real duplicate registration preserved source pair; no body ran; repairing one declaration executed valid case",flush=True)


    def test_workspace_unit_identity_is_namespaced_per_native_member(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-workspace-identity-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"cx.toml").write_text('''[workspace]
default="left"
[workspace.members]
left="left"
right="right"
''')
            common=["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            for member,body in [("left",'CX_CHECK(true);'),("right",'CX_SKIP("local optional case");')]:
                directory=root/member
                directory.mkdir()
                source=f'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
CX_TEST("shared", "identity") {{ {body} }}
int main(int argc,char** argv) {{
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}}
'''
                (directory/"units.cpp").write_text(source)
                sources=[member+"/units.cpp"]+common
                (directory/"cx.toml").write_text(f'''[package]
name="{member}"
version="0.1.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
output="{member}"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","--workspace","--dev")
            full=call("test","--workspace","--locked","-j2")
            left="left/unit/shared/identity"
            right="right/unit/shared/identity"
            self.assertEqual(set(full["cases"]),{left,right})
            self.assertEqual(set(full["unitRunners"]),{"left/unit","right/unit"})
            self.assertEqual((full["passed"],full["failed"],full["skipped"]),(1,0,1))
            self.assertEqual(full["cases"][left]["unitId"],"shared/identity")
            self.assertEqual(full["cases"][right]["unitId"],"shared/identity")
            self.assertEqual(full["cases"][left]["outcome"],"passed")
            self.assertEqual(full["cases"][right]["outcome"],"skipped")
            left_runner=full["unitRunners"]["left/unit"]
            right_runner=full["unitRunners"]["right/unit"]
            self.assertNotEqual(left_runner["program"],right_runner["program"])
            self.assertEqual(left_runner["problem"],"")
            self.assertEqual(right_runner["problem"],"")
            selected=call("test","--workspace","--locked","--case",right,"-j2")
            self.assertEqual(set(selected["cases"]),{right})
            self.assertEqual(set(selected["unitRunners"]),{"right/unit"})
            self.assertEqual((selected["passed"],selected["failed"],selected["skipped"]),(0,0,1))
            print("two real workspace binaries sharing one unit ID remain distinct; exact workspace case runs only selected member",flush=True)


    def test_manifest_literal_selector_group_and_cli_replacement(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-selectors-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
using namespace cx::test;
namespace {
const Registrar a("group", "x.* alpha", TestFunction([](Context&){CX_CHECK(true);}),
                  SourceLocation::current(), {"configured"});
const Registrar b("group", "x.* beta", TestFunction([](Context&){CX_SKIP("optional");}),
                  SourceLocation::current(), {"team.*"});
const Registrar c("group", "ordinary", TestFunction([](Context&){CX_CHECK(true);}),
                  SourceLocation::current(), {"team.*"});
const Registrar d("group", "xZZ alpha", TestFunction([](Context&){CX_REQUIRE(false);}),
                  SourceLocation::current(), {"configured"});
const Registrar e("group", "ordinary2", TestFunction([](Context&){CX_REQUIRE(false);}),
                  SourceLocation::current(), {"teamZZ"});
}
int main(int argc,char** argv) {
    return run_main(registry(),argc,argv,std::cout,std::cerr);
}
''')
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            (root/"cx.toml").write_text(f'''[package]
name="registered-selectors"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
name="x.*"
tag="configured"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","--dev")
            prefix="registered-selectors/unit"
            alpha=prefix+"/group/x.%2A%20alpha"
            beta=prefix+"/group/x.%2A%20beta"
            ordinary=prefix+"/group/ordinary"
            def observed(*options):
                report=call("test","--locked","-j2",*options)
                runner=report["unitRunners"][prefix]
                self.assertEqual(runner["problem"],"")
                self.assertEqual(runner["exitCode"],0)
                return report,runner["arguments"]
            default,args=observed()
            self.assertEqual(set(default["cases"]),{alpha})
            self.assertEqual(args[args.index("--name")+1],"x.*")
            self.assertEqual(args[args.index("--tag")+1],"configured")
            tag,args=observed("--tag","team.*")
            self.assertEqual(set(tag["cases"]),{beta,ordinary})
            self.assertEqual((tag["passed"],tag["failed"],tag["skipped"]),(1,0,1))
            self.assertNotIn("--name",args)
            self.assertEqual(args[args.index("--tag")+1],"team.*")
            both,args=observed("--filter","x.*","--tag","team.*")
            self.assertEqual(set(both["cases"]),{beta})
            self.assertEqual((both["passed"],both["failed"],both["skipped"]),(0,0,1))
            self.assertEqual(args[args.index("--name")+1],"x.*")
            self.assertEqual(args[args.index("--tag")+1],"team.*")
            print("manifest selectors AND literal; CLI tag replaces selector group; CLI name+tag AND, regex-looking decoys excluded",flush=True)


    def test_manifest_native_target_patterns_still_gate_exact_selection(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-target-pattern-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
#include <fstream>
CX_TEST("case", "quick") { CX_CHECK(true); }
CX_TEST("case", "blocked") {
    std::ofstream("blocked-ran.txt") << "unexpected runner entry";
    CX_REQUIRE(false);
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            (root/"cx.toml").write_text(f'''[package]
name="registered-pattern"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
[[native.tests]]
label="quick"
[native.tests.test-runner]
kind="cx-test"
name="quick"
[[native.tests]]
label="blocked"
[native.tests.test-runner]
kind="cx-test"
name="blocked"
[selection.tests]
field="id"
include=["registered-pattern/quick","registered-pattern/blocked"]
exclude=["registered-pattern/blocked"]
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","--dev")
            quick="registered-pattern/quick"
            blocked="registered-pattern/blocked"
            listed=call("test","--list","--locked")
            self.assertEqual(set(listed["cases"]),{quick})
            self.assertEqual(listed["selection"][blocked],"excluded by manifest target pattern")
            full=call("test","--locked","-j2")
            self.assertEqual(set(full["cases"]),{quick+"/case/quick"})
            self.assertEqual(set(full["unitRunners"]),{quick})
            self.assertEqual(full["selection"][blocked],"excluded by manifest target pattern")
            self.assertEqual(full["passed"],1)
            excluded=call("test","--locked","--case",blocked+"/case/blocked","-j2",status=1)
            self.assertEqual(excluded["error"]["code"],"test-selection")
            self.assertNotIn("unitRunners",excluded)
            self.assertFalse((root/"blocked-ran.txt").exists())
            print("manifest target pattern gates listing, run and excluded exact case; blocked body never entered",flush=True)


    def test_manifest_seed_and_explicit_zero_cli_replay_actual_order(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-seed-replay-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
CX_TEST("seed", "d") { std::cout << "d"; CX_CHECK(true); }
CX_TEST("seed", "a") { std::cout << "a"; CX_CHECK(true); }
CX_TEST("seed", "c") { std::cout << "c"; CX_CHECK(true); }
CX_TEST("seed", "b") { std::cout << "b"; CX_CHECK(true); }
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            (root/"cx.toml").write_text(f'''[package]
name="registered-seed-replay"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
seed=31
repeat=2
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","--dev")
            prefix="registered-seed-replay/unit"
            def actual(expected_seed,*options):
                outer=call("test","--locked","-j2",*options)
                child=outer["unitRunners"][prefix]
                self.assertEqual(child["problem"],"")
                args=child["arguments"]
                self.assertEqual(args[args.index("--seed")+1],str(expected_seed))
                self.assertEqual(outer["passed"],4)
                report=child["report"]
                self.assertEqual(report["seed"],expected_seed)
                self.assertEqual((report["selected"],report["repeat"],report["passed"]),(4,2,8))
                records=report["tests"]
                first=[r["info"]["id"] for r in records[:4]]
                self.assertEqual(set(first),{"seed/a","seed/b","seed/c","seed/d"})
                self.assertEqual([r["info"]["id"] for r in records[4:]],first)
                self.assertEqual([r["repetition"] for r in records],[0]*4+[1]*4)
                for row in records:
                    self.assertEqual(row["output"]["stdout"],row["info"]["name"])
                return first
            actual(31)
            zero=actual(0,"--seed","0")
            replay=actual(0,"--seed","0")
            self.assertEqual(replay,zero)
            print("manifest seed31 and CLI seed0 propagate; each 2x4 actual run complete, explicit zero replay stable",flush=True)


    def test_actual_fixture_exceptions_preserve_phase_and_unknown_source(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-fixture-phases-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
#include <stdexcept>
using namespace cx::test;
namespace {
struct Example final : Fixture {
    Phase failure;
    explicit Example(Phase phase) : failure(phase) {}
    void set_up(Context&) override {
        std::cout << "s";
        if (failure == Phase::setup) throw std::runtime_error("setup failed");
    }
    void body(Context&) override {
        std::cout << "b";
        if (failure == Phase::body) throw std::runtime_error("body failed");
    }
    void tear_down(Context&) override {
        std::cout << "t";
        if (failure == Phase::teardown) throw 7;
    }
};
const Registrar construction("exceptions", "construction", FixtureFactory([]() -> std::unique_ptr<Fixture> {
    throw std::runtime_error("construction failed");
}));
const Registrar setup("exceptions", "setup", FixtureFactory([] {
    return std::make_unique<Example>(Phase::setup);
}));
const Registrar body("exceptions", "body", FixtureFactory([] {
    return std::make_unique<Example>(Phase::body);
}));
const Registrar teardown("exceptions", "teardown", FixtureFactory([] {
    return std::make_unique<Example>(Phase::teardown);
}));
}
CX_TEST("exceptions", "ok") { CX_CHECK(true); }
int main(int argc,char** argv) {
    return run_main(registry(),argc,argv,std::cout,std::cerr);
}
''')
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            (root/"cx.toml").write_text(f'''[package]
name="registered-fixture-phases"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","--dev")
            prefix="registered-fixture-phases/unit"
            report=call("test","--locked","-j2",status=1)
            runner=report["unitRunners"][prefix]
            self.assertEqual(runner["problem"],"")
            self.assertEqual(runner["exitCode"],1)
            self.assertEqual((report["passed"],report["failed"],report["skipped"]),(1,4,0))
            self.assertEqual(len(runner["report"]["tests"]),5)
            phases={
                "construction":("",(False,False,False,False,False,False)),
                "setup":("st",(True,False,False,False,True,True)),
                "body":("sbt",(True,True,True,False,True,True)),
                "teardown":("sbt",(True,True,True,True,True,False))}
            for phase,(captured,flags) in phases.items():
                row=report["cases"][prefix+"/exceptions/"+phase]
                self.assertEqual(row["outcome"],"failed")
                part=row["repetitions"][0]
                self.assertTrue(part["info"]["source"]["file"].endswith("units.cpp"))
                self.assertEqual(tuple(part[key] for key in
                    ("setup_started","setup_completed","body_started","body_completed",
                     "teardown_started","teardown_completed")),flags)
                self.assertEqual(part["output"]["stdout"],captured)
                self.assertEqual(len(part["events"]),1)
                event=part["events"][0]
                self.assertEqual((event["kind"],event["phase"]),("exception",phase))
                self.assertEqual(event["source"],{"file":"","function":"","line":0,"column":0})
                expected="uncaught non-standard exception" if phase=="teardown" else "uncaught exception: "+phase+" failed"
                self.assertEqual(event["message"],expected)
            self.assertEqual(report["cases"][prefix+"/exceptions/ok"]["outcome"],"passed")
            print("actual construction/setup/body/teardown exception phases and cleanup flags; empty/zero unknown exception source, real registration location",flush=True)


    def test_explicit_manifest_registered_runner_uses_member_directory(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-manifest-cwd-") as tmp:
            base=Path(tmp)
            root=base/"workspace"
            member=root/"member"
            caller=base/"caller"
            member.mkdir(parents=True)
            caller.mkdir()
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"cx.toml").write_text('''[workspace]
default="registered-cwd"
[workspace.members]
registered-cwd="member"
''')
            (root/"cwd.txt").write_text("workspace")
            (member/"cwd.txt").write_text("member")
            (caller/"cwd.txt").write_text("caller")
            (member/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
#include <fstream>
#include <string>
CX_TEST("directory", "reads") {
    std::ifstream input("cwd.txt");
    std::string text;
    CX_REQUIRE(bool(input >> text));
    std::cout << text;
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            sources=["member/units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            (member/"cx.toml").write_text(f'''[package]
name="registered-cwd"
version="0.1.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args,cwd=root,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=cwd,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","--dev","-p","registered-cwd")
            prefix="registered-cwd/unit"
            ordinary=call("test","--locked","-p","registered-cwd","-j2",cwd=member)
            explicit=call("--manifest-path",str(root/"cx.toml"),"test","--locked","-p","registered-cwd","-j2",cwd=caller)
            for report,expected,expected_dir in [(ordinary,"workspace",root),(explicit,"member",member)]:
                runner=report["unitRunners"][prefix]
                self.assertEqual(runner["problem"],"")
                self.assertEqual(Path(runner["directory"]),expected_dir)
                self.assertEqual(report["passed"],1)
                self.assertEqual(set(report["cases"]),{prefix+"/directory/reads"})
                part=report["cases"][prefix+"/directory/reads"]["repetitions"][0]
                self.assertEqual(part["output"]["stdout"],expected)
            self.assertEqual(ordinary["unitRunners"][prefix]["program"],explicit["unitRunners"][prefix]["program"])
            self.assertFalse((caller/"cx.lock").exists())
            print("actual registered runner working directory: legacy workspace root, explicit selected member, external caller unaffected",flush=True)


    def test_actual_binary_capture_survives_public_json_report_bound(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-binary-output-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
#include <string>
CX_TEST("capture", "binary") {
    const char bytes[] = {'A', '\0', char(0xFF), char(0xC0), char(0xAF)};
    std::cout.write(bytes, sizeof bytes);
    std::cout << std::string(65532, 'x');
    std::cerr << "e\xE2\x82\xAC";
    CX_CHECK(std::cout.good() && std::cerr.good());
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            (root/"cx.toml").write_text(f'''[package]
name="registered-binary-output"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}; prefix={result.stdout[:1000]}")
            call("lock","--dev")
            outer=call("test","--locked","-j2")
            prefix="registered-binary-output/unit"
            runner=outer["unitRunners"][prefix]
            self.assertEqual(runner["problem"],"")
            self.assertEqual(runner["exitCode"],0)
            self.assertEqual(runner["stderr"],"")
            self.assertEqual(outer["passed"],1)
            child=runner["report"]["tests"][0]["output"]
            row=outer["cases"][prefix+"/capture/binary"]["repetitions"][0]["output"]
            self.assertEqual(row,child)
            self.assertEqual(bytes(row["stdout_bytes"]),b"A\x00\xff\xc0\xaf"+b"x"*65531)
            self.assertEqual(row["stdout"],"A\x00"+"\ufffd"*3+"x"*65531)
            self.assertEqual(bytes(row["stderr_bytes"]),b"e\xe2\x82\xac")
            self.assertEqual(row["stderr"],"e€")
            self.assertTrue(row["stdout_truncated"])
            self.assertFalse(row["stderr_truncated"])
            print("actual binary report default 65536-byte stdout cap; raw bytes, UTF8 replacement, independent stderr and truncation retained",flush=True)


    def test_actual_registry_report_disagrees_with_wrapper_exit_then_repairs(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-exit-disagreement-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            source=root/"units.cpp"
            program=r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
CX_TEST("protocol", "passes") {
    std::cout << "executed";
    CX_CHECK(true);
}
int main(int argc,char** argv) {
    const auto status = cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
    return status == 0 ? 7 : status;
}
'''
            source.write_text(program)
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            (root/"cx.toml").write_text(f'''[package]
name="registered-exit-disagreement"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","--dev")
            prefix="registered-exit-disagreement/unit"
            rejected=call("test","--locked","-j2",status=1)
            child=rejected["unitRunners"][prefix]
            self.assertEqual(child["exitCode"],7)
            self.assertIn("outcome disagrees with the actual process exit",child["problem"])
            self.assertIsNone(child["invocations"])
            self.assertEqual(rejected["registeredInvocations"],{"runnerTargets":1,"validatedRunnerTargets":0,
                "invalidRunnerTargets":1,"runnerErrors":1,"planned":0,"completed":0,"notRun":0,"passed":0,"failed":0,"skipped":0})
            self.assertEqual((rejected["passed"],rejected["failed"],rejected["skipped"]),(0,1,0))
            self.assertEqual(set(rejected["cases"]),{prefix})
            self.assertEqual(rejected["cases"][prefix]["kind"],"runner-error")
            self.assertEqual(rejected["cases"][prefix]["status"],7)
            self.assertEqual(child["report"]["passed"],1)
            self.assertEqual(child["report"]["exit_code"],0)
            self.assertEqual(child["report"]["tests"][0]["output"]["stdout"],"executed")
            self.assertEqual(json.loads(child["stdout"]),child["report"])
            # Repair only the public entry point's return, not its genuine case.
            source.write_text(program.replace("return status == 0 ? 7 : status;","return status;"))
            repaired=call("test","--locked","-j2")
            member=repaired["unitRunners"][prefix]
            self.assertEqual(member["exitCode"],0)
            self.assertEqual(member["problem"],"")
            self.assertEqual(repaired["passed"],1)
            self.assertEqual(set(repaired["cases"]),{prefix+"/protocol/passes"})
            self.assertEqual(repaired["cases"][prefix+"/protocol/passes"]["repetitions"][0]["output"]["stdout"],"executed")
            print("actual registry passed report but wrapper exit7 rejected; retained child report/raw stdout; repaired entrypoint pass",flush=True)


    def test_workspace_registered_and_legacy_adapter_targets_can_coexist(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-legacy-workspace-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            for header in ("test.hpp","criteria.hpp"):
                shutil.copyfile(checkout/"support/cx"/header,root/"support/cx"/header)
            shutil.copytree(checkout/"third_party/include/nlohmann",root/"third_party/include/nlohmann")
            (root/"cx.toml").write_text('''[workspace]
default="registered"
[workspace.members]
registered="registered"
legacy="legacy"
''')
            (root/"registered").mkdir()
            (root/"legacy").mkdir()
            (root/"registered"/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
CX_TEST("native", "optional") { CX_SKIP("optional"); }
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            sources=["registered/units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            (root/"registered"/"cx.toml").write_text(f'''[package]
name="registered"
version="0.1.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
output="registered"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            (root/"legacy"/"main.cpp").write_text(r'''#include <cx/test.hpp>
int main(int argc,char** argv) {
    return cx::scenario(argc,argv,"answer",[](const cx::json& input) {return input.at("value");});
}
''')
            legacy_args=["sample",'{"value":7,"want":7}',"answer"]
            (root/"legacy"/"cx.toml").write_text(f'''[package]
name="legacy"
version="0.1.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
output="legacy"
modules=false
sources=["legacy/main.cpp"]
arguments={json.dumps(legacy_args)}
[native.common]
includes=["support","third_party/include"]
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","--workspace","--dev")
            full=call("test","--workspace","--locked","-j2")
            reg="registered/unit/native/optional"
            old="legacy/unit"
            self.assertEqual(set(full["cases"]),{reg,old})
            self.assertEqual(set(full["unitRunners"]),{"registered/unit"})
            self.assertEqual((full["passed"],full["failed"],full["skipped"]),(1,0,1))
            self.assertEqual(full["cases"][reg]["outcome"],"skipped")
            self.assertEqual(full["cases"][old]["status"],0)
            self.assertEqual(full["cases"][old]["arguments"],legacy_args)
            self.assertEqual(full["cases"][old]["observation"]["actual"],7)
            chosen=call("test","--workspace","--locked","--case",old,"-j2")
            self.assertEqual(set(chosen["cases"]),{old})
            self.assertNotIn("unitRunners",chosen)
            self.assertEqual(chosen["passed"],1)
            self.assertEqual(chosen["cases"][old]["observation"]["actual"],7)
            print("real native registry and legacy JSON scenario coexist; workspace counts pass/skip; exact legacy selection keeps legacy contract",flush=True)


    def test_runner_options_apply_to_selected_registry_not_excluded_legacy(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-mixed-options-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"cx.toml").write_text('''[workspace]
default="registered"
[workspace.members]
registered="registered"
legacy="legacy"
''')
            (root/"registered").mkdir()
            (root/"legacy").mkdir()
            (root/"registered"/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
CX_TEST("registry", "case") { CX_CHECK(true); }
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            sources=["registered/units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            (root/"registered"/"cx.toml").write_text(f'''[package]
name="registered"
version="0.1.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
output="registered"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            (root/"legacy"/"main.cpp").write_text(r'''#include <fstream>
int main() {
    std::ofstream("legacy-ran.txt") << "legacy";
    return 0;
}
''')
            (root/"legacy"/"cx.toml").write_text('''[package]
name="legacy"
version="0.1.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
output="legacy"
modules=false
sources=["legacy/main.cpp"]
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","--workspace","--dev")
            reg="registered/unit/registry/case"
            old="legacy/unit"
            result=call("test","--workspace","--locked","--case",reg,"--repeat","2","--seed","0","--max-invocations","2","-j2")
            self.assertEqual(set(result["cases"]),{reg})
            self.assertEqual(result["passed"],1)
            runner=result["unitRunners"]["registered/unit"]
            self.assertEqual((runner["report"]["seed"],runner["report"]["passed"]),(0,2))
            self.assertEqual([p["repetition"] for p in result["cases"][reg]["repetitions"]],[0,1])
            self.assertFalse((root/"legacy-ran.txt").exists())
            unsupported=call("test","--workspace","--locked","--case",old,"--repeat","2","-j2",status=1)
            self.assertEqual(unsupported["error"]["code"],"test-runner")
            self.assertIn("--repeat requires an explicitly configured native cx-test target",unsupported["error"]["message"])
            self.assertFalse((root/"legacy-ran.txt").exists())
            unsupported_seed=call("test","--workspace","--locked","--case",old,
                                  "--seed","0","--max-invocations","2","-j2",status=1)
            self.assertEqual(unsupported_seed["error"]["code"],"test-runner")
            self.assertIn("--seed/--max-invocations require an explicitly configured native cx-test target",
                          unsupported_seed["error"]["message"])
            self.assertFalse((root/"legacy-ran.txt").exists())
            ordinary=call("test","--workspace","--locked","--case",old,"-j2")
            self.assertEqual(set(ordinary["cases"]),{old})
            self.assertEqual((root/"legacy-ran.txt").read_text(),"legacy")
            print("exclusive registered selection accepts runner options; selected legacy rejects them without entering; ordinary legacy still runs",flush=True)


    def test_affected_registered_runner_reobserves_runtime_input_change(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-affected-runtime-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
#include <fstream>
#include <string>
CX_TEST("runtime", "reads") {
    std::ifstream stream("runtime.txt");
    std::string text;
    CX_REQUIRE(bool(stream >> text));
    std::cout << text;
    CX_CHECK(text == "valid");
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            data=root/"runtime.txt"
            data.write_text("valid")
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            (root/"cx.toml").write_text(f'''[package]
name="registered-affected-runtime"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","--dev")
            prefix="registered-affected-runtime/unit"
            identity=prefix+"/runtime/reads"
            first=call("test","--locked","-j2")
            self.assertEqual(first["passed"],1)
            self.assertEqual(first["cases"][identity]["repetitions"][0]["output"]["stdout"],"valid")
            # Only an ordinary runtime file changes; no compile source edits.
            data.write_text("invalid")
            changed=call("test","--locked","--affected","-j2",status=1)
            self.assertEqual(changed["failed"],1)
            self.assertEqual(changed["unitRunners"][prefix]["exitCode"],1)
            self.assertIn("rerun",changed["selection"][identity])
            failure=changed["cases"][identity]["repetitions"][0]
            self.assertEqual(failure["output"]["stdout"],"invalid")
            self.assertEqual(failure["status"],"failed")
            self.assertTrue(any(e["kind"]=="assertion" and not e["passed"] for e in failure["events"]))
            data.write_text("valid")
            repaired=call("test","--locked","--affected","-j2")
            self.assertEqual(repaired["passed"],1)
            self.assertEqual(repaired["unitRunners"][prefix]["problem"],"")
            self.assertEqual(repaired["cases"][identity]["outcome"],"passed")
            self.assertIn("rerun",repaired["selection"][identity])
            self.assertEqual(repaired["cases"][identity]["repetitions"][0]["output"]["stdout"],"valid")
            print("affected native registry reobserves changed ordinary runtime file, pass/fail/pass without stale logical result",flush=True)


    def test_per_invocation_budget_and_exact_cli_override_are_independent(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-invocation-budget-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <fstream>
#include <iostream>
CX_TEST("budget", "case") {
    std::ofstream log("entered.txt",std::ios::app);
    log << "x";
    CX_CHECK(log.good());
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            sources=["units.cpp"]+[ "support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            (root/"cx.toml").write_text(f'''[package]
name="registered-invocation-budget"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
[[native.tests]]
label="quick"
[native.tests.test-runner]
kind="cx-test"
repeat=2
seed=0
max-invocations=2
[[native.tests]]
label="limited"
[native.tests.test-runner]
kind="cx-test"
repeat=2
seed=17
max-invocations=1
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","--dev")
            quick="registered-invocation-budget/quick"
            limited="registered-invocation-budget/limited"
            observed=call("test","--locked","-j2",status=1)
            left=observed["unitRunners"][quick]
            right=observed["unitRunners"][limited]
            self.assertEqual(left["program"],right["program"])
            self.assertEqual((left["exitCode"],left["report"]["seed"],left["report"]["passed"]),(0,0,2))
            self.assertEqual((right["exitCode"],right["report"]["seed"]),(2,17))
            self.assertIn("selected test invocations exceed the configured limit",right["problem"])
            self.assertEqual(right["report"]["tests"],[])
            self.assertEqual((observed["passed"],observed["failed"],observed["skipped"]),(1,1,0))
            self.assertEqual(set(observed["cases"]),{quick+"/budget/case",limited})
            self.assertEqual(observed["cases"][limited]["kind"],"runner-error")
            self.assertEqual((root/"entered.txt").read_text(),"xx")
            chosen=call("test","--locked","--case",limited+"/budget/case","--max-invocations","2","-j2")
            runner=chosen["unitRunners"][limited]
            self.assertEqual(set(chosen["unitRunners"]),{limited})
            self.assertEqual(set(chosen["cases"]),{limited+"/budget/case"})
            self.assertEqual(runner["report"]["passed"],2)
            self.assertEqual(runner["report"]["seed"],17)
            self.assertEqual(runner["arguments"][runner["arguments"].index("--max-invocations")+1],"2")
            self.assertEqual((root/"entered.txt").read_text(),"xxxx")
            print("independent real invocation budgets/seed, limit rejects before body; exact CLI override runs only limited label",flush=True)


    def _assert_registered_static_dependency_update(self, role):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-static-"+role+"-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"cx.toml").write_text('''[workspace]
default="registered"
[workspace.members]
registered="registered"
fixture="fixture"
''')
            (root/"registered").mkdir()
            (root/"fixture").mkdir()
            library=root/"fixture"/"value.cpp"
            library.write_text("int fixture_value(){return 7;}\n")
            (root/"fixture"/"cx.toml").write_text('''[package]
name="fixture"
version="0.1.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="static"
output="libfixture.a"
modules=false
sources=["fixture/value.cpp"]
''')
            (root/"registered"/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
int fixture_value();
CX_TEST("dependency", "fixture") {
    const auto value=fixture_value();
    std::cout << value;
    CX_CHECK(value == 7);
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            sources=["registered/units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            (root/"registered"/"cx.toml").write_text(f'''[package]
name="registered"
version="0.1.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[{role}]
fixture="workspace"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","-p","registered","--dev")
            prefix="registered/unit"
            identity=prefix+"/dependency/fixture"
            initial=call("test","-p","registered","--locked","-j2")
            self.assertEqual(initial["passed"],1)
            self.assertEqual(initial["cases"][identity]["repetitions"][0]["output"]["stdout"],"7")
            library.write_text("int fixture_value(){return 8;}\n")
            changed=call("test","-p","registered","--locked","--affected","-j2",status=1)
            self.assertEqual(changed["failed"],1)
            self.assertEqual(changed["unitRunners"][prefix]["exitCode"],1)
            self.assertEqual(changed["cases"][identity]["repetitions"][0]["output"]["stdout"],"8")
            library.write_text("int fixture_value(){return 7;}\n")
            repaired=call("test","-p","registered","--locked","--affected","-j2")
            self.assertEqual(repaired["passed"],1)
            self.assertEqual(repaired["cases"][identity]["repetitions"][0]["output"]["stdout"],"7")
            print(f"actual registered native test links local {role} static archive; changed dependency 7→8→7 observed as pass/fail/pass",flush=True)


    def test_registered_runner_links_dev_static_dependency_and_reobserves_update(self):
        self._assert_registered_static_dependency_update("dev-dependencies")

    def test_registered_runner_links_production_static_dependency_and_reobserves_update(self):
        self._assert_registered_static_dependency_update("dependencies")


    def test_registered_native_arguments_conflict_rejected_before_execution(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-argument-conflict-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
#include <fstream>
CX_TEST("configured", "passes") {
    std::ofstream("entered.txt") << "actual";
    CX_CHECK(true);
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            manifest=root/"cx.toml"
            config=f'''[package]
name="registered-argument-conflict"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
arguments=["literal legacy argument"]
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
name="passes"
'''
            manifest.write_text(config)
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","--dev")
            rejected=call("test","--list","--locked",status=1)
            self.assertEqual(rejected["error"]["code"],"test-runner")
            self.assertIn("native.arguments is reserved for legacy executables",rejected["error"]["message"])
            failed=call("test","--locked","-j2",status=1)
            self.assertEqual(failed["error"]["code"],"test-runner")
            self.assertIn("native.arguments is reserved for legacy executables",failed["error"]["message"])
            self.assertNotIn("unitRunners",failed)
            self.assertFalse((root/"entered.txt").exists())
            self.assertFalse(any((root/".cx/native").rglob("*.o")))
            self.assertFalse(any(p.is_file() for p in (root/".cx/native").glob("*/bin/**/*")))
            # Empty legacy argument arrays are harmless; runner flags remain explicit.
            manifest.write_text(config.replace('arguments=["literal legacy argument"]','arguments=[]'))
            call("lock","--dev")
            actual=call("test","--locked","-j2")
            prefix="registered-argument-conflict/unit"
            runner=actual["unitRunners"][prefix]
            self.assertEqual(actual["passed"],1)
            self.assertEqual(set(actual["cases"]),{prefix+"/configured/passes"})
            self.assertEqual(runner["problem"],"")
            self.assertIn("--name",runner["arguments"])
            self.assertNotIn("literal legacy argument",runner["arguments"])
            self.assertEqual((root/"entered.txt").read_text(),"actual")
            print("nonempty legacy native.arguments rejected by list and execution before body/build; empty repaired declaration actual pass",flush=True)


    def test_registered_adapter_requires_explicit_manifest_opt_in(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-explicit-optin-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
#include <fstream>
CX_TEST("migration", "passes") {
    std::ofstream("entered.txt",std::ios::app) << "x";
    CX_CHECK(true);
}
CX_TEST("migration", "optional") { CX_SKIP("optional"); }
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            manifest=root/"cx.toml"
            config=f'''[package]
name="registered-optin"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
arguments=["--format","json"]
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
'''
            manifest.write_text(config)
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","--dev")
            old=call("test","--locked","-j2")
            prefix="registered-optin/unit"
            self.assertEqual(set(old["cases"]),{prefix})
            self.assertEqual(old["cases"][prefix]["status"],0)
            self.assertEqual(old["cases"][prefix]["arguments"],["--format","json"])
            self.assertNotIn("unitRunners",old)
            self.assertEqual((old["passed"],old["failed"],old["skipped"]),(1,0,0))
            self.assertEqual((root/"entered.txt").read_text(),"x")
            # Same source/executable entry, but authorize the explicit adapter.
            manifest.write_text(config.replace('arguments=["--format","json"]\n',"")+
                                '[native.test-runner]\nkind="cx-test"\n')
            call("lock","--dev")
            adapted=call("test","--locked","-j2")
            child=adapted["unitRunners"][prefix]
            self.assertEqual(child["exitCode"],0)
            self.assertEqual(child["problem"],"")
            self.assertEqual(set(adapted["cases"]),{prefix+"/migration/passes",prefix+"/migration/optional"})
            self.assertEqual((adapted["passed"],adapted["failed"],adapted["skipped"]),(1,0,1))
            self.assertEqual(child["arguments"][:2],["--format","json"])
            self.assertEqual((root/"entered.txt").read_text(),"xx")
            print("actual same registered binary uses legacy process-level report unless explicitly opted in; configured adapter preserves real unit skip/pass",flush=True)


    def test_locked_registered_manifest_selector_edit_requires_explicit_relock(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-selector-lock-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
#include <fstream>
CX_TEST("configured", "first") {
    std::ofstream("entered.txt",std::ios::app) << "a";
    CX_CHECK(true);
}
CX_TEST("configured", "second") {
    std::ofstream("entered.txt",std::ios::app) << "b";
    CX_SKIP("optional");
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            manifest=root/"cx.toml"
            config=f'''[package]
name="registered-selector-lock"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
name="first"
'''
            manifest.write_text(config)
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","--dev")
            prefix="registered-selector-lock/unit"
            initial=call("test","--locked","-j2")
            self.assertEqual(initial["passed"],1)
            self.assertEqual(set(initial["cases"]),{prefix+"/configured/first"})
            self.assertEqual((root/"entered.txt").read_text(),"a")
            manifest.write_text(config.replace('name="first"','name="second"'))
            stale=call("test","--locked","-j2",status=1)
            self.assertEqual(stale["error"]["code"],"locked")
            self.assertNotIn("unitRunners",stale)
            self.assertEqual((root/"entered.txt").read_text(),"a")
            # A stale lock may not be silently repaired by a second locked invocation.
            listed=call("test","--locked","--list",status=1)
            self.assertEqual(listed["error"]["code"],"locked")
            self.assertEqual((root/"entered.txt").read_text(),"a")
            call("lock","--dev")
            new=call("test","--locked","-j2")
            self.assertEqual(set(new["cases"]),{prefix+"/configured/second"})
            self.assertEqual((new["passed"],new["failed"],new["skipped"]),(0,0,1))
            self.assertEqual((root/"entered.txt").read_text(),"ab")
            print("locked manifest runner selector change refused test/list without entry; explicit relock runs newly selected actual skip",flush=True)


    def test_exact_target_prefix_keeps_configured_selectors_but_unit_id_replaces(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-target-prefix-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
#include <fstream>
using namespace cx::test;
namespace {
const Registrar good("group","passes", TestFunction([](Context&) {
    std::ofstream("entered.txt",std::ios::app) << "a";
    CX_CHECK(true);
}), SourceLocation::current(), {"fast"});
const Registrar other("group","optional", TestFunction([](Context&) {
    std::ofstream("entered.txt",std::ios::app) << "b";
    CX_SKIP("optional");
}), SourceLocation::current(), {"slow"});
}
int main(int argc,char** argv) {
    return run_main(registry(),argc,argv,std::cout,std::cerr);
}
''')
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            (root/"cx.toml").write_text(f'''[package]
name="registered-target-prefix"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
name="passes"
tag="fast"
repeat=2
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","--dev")
            prefix="registered-target-prefix/unit"
            listed=call("test","--locked","--list","--case",prefix)
            self.assertEqual(set(listed["cases"]),{prefix})
            self.assertNotIn("unitRunners",listed)
            self.assertFalse((root/"entered.txt").exists())
            target=call("test","--locked","--case",prefix,"-j2")
            runner=target["unitRunners"][prefix]
            args=runner["arguments"]
            self.assertEqual(args[args.index("--name")+1],"passes")
            self.assertEqual(args[args.index("--tag")+1],"fast")
            self.assertNotIn("--id",args)
            self.assertEqual(set(target["cases"]),{prefix+"/group/passes"})
            self.assertEqual((target["passed"],runner["report"]["passed"]),(1,2))
            self.assertEqual((root/"entered.txt").read_text(),"aa")
            unit=call("test","--locked","--case",prefix+"/group/optional","-j2")
            runner=unit["unitRunners"][prefix]
            args=runner["arguments"]
            self.assertNotIn("--name",args)
            self.assertNotIn("--tag",args)
            self.assertEqual(args[args.index("--id")+1],"group/optional")
            self.assertEqual(set(unit["cases"]),{prefix+"/group/optional"})
            self.assertEqual((unit["skipped"],runner["report"]["skipped"]),(1,2))
            self.assertEqual((root/"entered.txt").read_text(),"aabb")
            print("exact runner target prefix retains manifest name/tag/repeat; exact unit ID replaces selectors but retains repeat",flush=True)


    def test_preview_cpp23_rejection_and_cpp26_registered_source_consumer(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-preview-mode-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <cx/test/matchers.hpp>
#include <expected>
#include <memory>
#include <iostream>
#include <string>
CX_TEST("preview", "value") {
    std::expected<std::unique_ptr<int>,std::string> value(std::make_unique<int>(23));
    CX_REQUIRE(value.has_value());
    CX_CHECK(cx::test::check_that(cx_test_context, **value, cx::test::equal_to(23), "preview value"));
    std::cout << __cplusplus;
}
CX_TEST("preview", "optional") { CX_SKIP("optional"); }
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            manifest=root/"cx.toml"
            config=f'''[package]
name="registered-preview-mode"
cpp=23
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
'''
            manifest.write_text(config)
            def call(*args,status=0,mode="26"):
                result=subprocess.run([CX,"--json",*args,"--cpp",mode,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            rejected=call("lock","--dev",mode="23",status=1)
            self.assertEqual(rejected["error"]["code"],"toml")
            self.assertIn("requires C++26 or later",rejected["error"]["message"])
            manifest.write_text(config.replace("cpp=23","cpp=26"))
            call("lock","--dev")
            report=call("test","--locked","-j2")
            prefix="registered-preview-mode/unit"
            child=report["unitRunners"][prefix]
            self.assertEqual(child["exitCode"],0)
            self.assertEqual(child["problem"],"")
            self.assertEqual((report["passed"],report["failed"],report["skipped"]),(1,0,1))
            self.assertEqual(set(report["cases"]),{prefix+"/preview/value",prefix+"/preview/optional"})
            output=report["cases"][prefix+"/preview/value"]["repetitions"][0]["output"]["stdout"]
            self.assertGreater(int(output),202302)
            self.assertLess(int(output),202900)
            print("actual preview C++23 rejected, CX --cpp 26 public header/source registry and matcher consumer, expected move-only value pass + optional skip, __cplusplus="+output,flush=True)


    def test_stable_cpp23_registered_source_consumer(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-stable-mode-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <cx/test/matchers.hpp>
#include <expected>
#include <memory>
#include <iostream>
#include <string>
CX_TEST("stable", "value") {
    std::expected<std::unique_ptr<int>,std::string> value(std::make_unique<int>(23));
    CX_REQUIRE(value.has_value());
    CX_CHECK(cx::test::check_that(cx_test_context, **value, cx::test::equal_to(23), "stable value"));
    std::cout << __cplusplus;
}
CX_TEST("stable", "optional") { CX_SKIP("optional"); }
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            manifest=root/"cx.toml"
            config=f'''[package]
name="registered-stable-mode"
cpp=23
[toolchain]
compiler="cxc"
channel="stable"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
'''
            manifest.write_text(config)
            def call(*args,status=0,mode="23"):
                result=subprocess.run([CX,"--json",*args,"--cpp",mode,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","--dev")
            report=call("test","--locked","-j2")
            prefix="registered-stable-mode/unit"
            child=report["unitRunners"][prefix]
            self.assertEqual(child["exitCode"],0)
            self.assertEqual(child["problem"],"")
            self.assertEqual((report["passed"],report["failed"],report["skipped"]),(1,0,1))
            self.assertEqual(set(report["cases"]),{prefix+"/stable/value",prefix+"/stable/optional"})
            output=report["cases"][prefix+"/stable/value"]["repetitions"][0]["output"]["stdout"]
            self.assertGreater(int(output),202002)
            self.assertLess(int(output),202600)
            print("actual stable CX --cpp 23 public header/source registry and matcher consumer, expected move-only value pass + optional skip, __cplusplus="+output,flush=True)


    def test_actual_cpp2_source_inside_native_registered_runner_project(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-cpp2-consumer-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"cx.toml").write_text("""[workspace]
default="registered"
[workspace.members]
registered="registered"
cpp2lib="cpp2lib"
""")
            (root/"registered").mkdir()
            (root/"cpp2lib").mkdir()
            cpp2=root/"cpp2lib"/"probe.cpp2"
            cpp2.write_text("probe: () -> int = 42;\n")
            (root/"cpp2lib"/"cx.toml").write_text("""[package]
name="cpp2lib"
version="0.1.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="static"
modules=false
output="libcpp2probe.a"
sources=["cpp2lib/probe.cpp2"]
""")
            (root/"registered"/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>
#include <iostream>
int probe();
CX_TEST("cpp2", "translated") {
    const auto value=probe();
    std::cout << value;
    CX_CHECK(value == 42);
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            sources=["registered/units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            (root/"registered"/"cx.toml").write_text(f'''[package]
name="registered"
version="0.1.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[dependencies]
cpp2lib="workspace"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            call("lock","--dev","-p","registered")
            prefix="registered/unit"
            identity=prefix+"/cpp2/translated"
            for expected,status in [(42,0),(41,1),(42,0)]:
                cpp2.write_text(f"probe: () -> int = {expected};\n")
                report=call("test","-p","registered","--locked","--affected","-j2",status=status)
                runner=report["unitRunners"][prefix]
                self.assertEqual(runner["problem"],"")
                self.assertEqual(runner["exitCode"],status)
                self.assertEqual(set(report["cases"]),{identity})
                row=report["cases"][identity]["repetitions"][0]
                self.assertEqual(row["output"]["stdout"],str(expected))
                self.assertEqual(row["status"],"passed" if status==0 else "failed")
            print("actual Strict Cpp2 archive and C++ registered runner linked probe; Cpp2 source-only 42→41→42 yields pass/fail/pass",flush=True)


    def test_actual_registered_consumer_of_relocated_runner_archive(self):
        self._assert_relocated_runner_archive_consumer(29, "preview")

    def test_actual_cpp23_registered_consumer_of_cpp29_runner_archive(self):
        self._assert_relocated_runner_archive_consumer(23, "stable")

    def test_actual_registered_consumer_installed_runtime_dev_scope(self):
        self._assert_relocated_runner_archive_consumer(29, "preview", role="dev-dependencies")

    def _assert_relocated_runner_archive_consumer(self, edition, channel, role="dependencies"):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-installed-runtime-") as tmp:
            root=Path(tmp)
            producer=root/"producer"
            consumer=root/"consumer"
            prefix=root/"prefix"
            producer.mkdir()
            consumer.mkdir()
            shutil.copytree(checkout/"support/cx/test",producer/"support/cx/test")
            name="registered-runtime-fixture"
            sources=["support/cx/test/"+part+".cpp" for part in
                ("runner_main","unit","capture_streams","event_listener","report","merge","junit_report","tap_report","jsonl_report")]
            (producer/"cx.toml").write_text(f'''[package]
name="{name}"
version="1.0.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="static"
output="libregistered-runtime.a"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
''')
            def call(cwd,*args,status=0):
                result=subprocess.run([CX,"--json",*args],cwd=cwd,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                try:
                    return json.loads(result.stdout)
                except json.JSONDecodeError as error:
                    self.fail(f"invalid CX JSON: {error}\nstdout={result.stdout}\nstderr={result.stderr}")
            built=call(producer,"build","--offline","-j2")
            report=built["artifactReport"]
            self.assertTrue(report["ok"])
            self.assertEqual(len(report["artifacts"]),1)
            artifact=report["artifacts"][0]
            self.assertEqual((artifact["package"],artifact["kind"]),(name,"static"))
            component=artifact["component"]
            report_file=root/"build-report.json"
            report_file.write_text(json.dumps(built))
            manifest=root/"layout.json"
            descriptor=f"lib/cps/{name}/{name}.cps"
            headers=["cx/test/unit.hpp","cx/test/runner_main.hpp","cx/test/matchers.hpp"]
            layout={"format":"cx-cps-native-package-layout/1","packages":[{
                "package":name,"version":"1.0.0","descriptor":descriptor,
                "sourceRoot":str(producer),
                "description":{"cps_version":"0.15","name":name,"version":"1.0.0",
                               "default_components":[component],"components":{component:{"type":"interface"}}},
                "configurations":[{"sourceConfiguration":artifact["configuration"],"configuration":"Debug",
                                   "artifacts":[{"node":artifact["node"],"destination":"lib/libregistered-runtime.a"}]}],
                "publicHeaders":[{"component":component,"sourceRoot":str(producer/"support"),
                                  "installInclude":"include","headers":headers}]}]}
            manifest.write_text(json.dumps(layout))
            installed=call(root,"cps","install-package","--installation",str(manifest),
                           "--artifacts",str(report_file),"--destination",str(prefix))
            self.assertTrue(installed["ok"] and installed["materialized"])
            moved=root/"moved"
            prefix.rename(moved)
            producer.rename(root/"retired-producer")
            self.assertFalse(Path(artifact["path"]).exists())
            for header in headers:
                self.assertTrue((moved/"include"/header).is_file())
            self.assertFalse((moved/"include/cx/test/capture_streams.hpp").exists())
            (consumer/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/matchers.hpp>
#include <iostream>
#if defined(REQUIRE_STABLE_CPP23)
static_assert(__cplusplus == 202302L);
#endif
CX_TEST("installed", "value") {
    CX_CHECK(cx::test::check_that(cx_test_context, 42, cx::test::equal_to(42), "installed matcher"));
    std::cout << "from installed archive";
}
CX_TEST("installed", "optional") { CX_SKIP("optional"); }
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            if edition == 23:
                units = consumer/"units.cpp"
                units.write_text("#define REQUIRE_STABLE_CPP23 1\n" + units.read_text())
            (consumer/"cx.toml").write_text(f'''[package]
name="registered-installed-consumer"
cpp={edition}
[toolchain]
compiler="cxc"
channel="{channel}"
[{role}]
runtime={{cps="{name}",descriptor="../moved/{descriptor}",version="1.0.0",exact=true,components=["{component}"],configuration="Debug"}}
[native]
kind="test"
label="unit"
modules=false
sources=["units.cpp"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            self.assertFalse((consumer/"support").exists())
            if role == "dev-dependencies":
                call(consumer,"lock","--offline")
                refused=call(consumer,"test","--locked","--offline","-j2",status=1)
                self.assertEqual(refused["error"]["code"],"cps",refused)
                self.assertIn("explicit CPS selection differs from the retained package lock",
                              refused["error"]["message"])
                self.assertNotIn("unitRunners",refused)
                self.assertFalse(any((consumer/".cx/native").rglob("*.o")))
            call(consumer,"lock","--dev","--offline")
            if role == "dev-dependencies":
                production=call(consumer,"tree","--locked","--offline")
                development=call(consumer,"tree","--locked","--dev","--offline")
                self.assertEqual(set(production["packages"]),{"registered-installed-consumer"})
                self.assertEqual(production["edges"],[])
                extra=set(development["packages"])-set(production["packages"])
                self.assertEqual(len(extra),1)
                edges={(edge["to"],edge["role"]) for edge in development["edges"]}
                self.assertEqual(edges,{(next(iter(extra)),"dev")})
            report=call(consumer,"test","--locked","--offline","-j2")
            prefix="registered-installed-consumer/unit"
            child=report["unitRunners"][prefix]
            self.assertEqual((report["passed"],report["failed"],report["skipped"]),(1,0,1))
            self.assertEqual(set(report["cases"]),{prefix+"/installed/value",prefix+"/installed/optional"})
            self.assertEqual(child["exitCode"],0)
            self.assertEqual(child["problem"],"")
            self.assertEqual(report["cases"][prefix+"/installed/value"]["repetitions"][0]["output"]["stdout"],
                             "from installed archive")
            if role == "dev-dependencies":
                self.assertEqual((child["report"]["passed"],child["report"]["failed"],
                                  child["report"]["skipped"]),(1,0,1))
                child_rows={test["info"]["id"]:test for test in child["report"]["tests"]}
                for unit_id in ("installed/value","installed/optional"):
                    row=report["cases"][prefix+"/"+unit_id]["repetitions"][0]
                    self.assertTrue(row["setup_completed"] and row["teardown_completed"])
                    self.assertEqual(child_rows[unit_id]["events"],row["events"])
                pass_row=child_rows["installed/value"]
                self.assertTrue(any(e["kind"]=="assertion" and e["passed"] and e["source"]["line"]>0
                                    for e in pass_row["events"]))
                skip_row=child_rows["installed/optional"]
                self.assertTrue(any(e["kind"]=="skip" and e["message"]=="optional" for e in skip_row["events"]))
                print("production lock rejected development test before compile/execution; dev lock exposes exactly one installed runtime dev edge; actual pass/skip child and parent events/counters match",flush=True)
            print(f"actual C++29 CX runner archive locally CPS installed and relocated; C++{edition} {channel} consumer uses only delivered header/archive, actual registered pass/skip",flush=True)


    def test_actual_registered_consumer_logging_adapter_jsonl(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-logging-consumer-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            shutil.copytree(checkout/"support/cx/logging",root/"support/cx/logging")
            (root/"support/cx/core").mkdir()
            shutil.copyfile(checkout/"support/cx/core/result.hpp",root/"support/cx/core/result.hpp")
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge",
                 "junit_report","tap_report","jsonl_report","logging")]
            sources += ["support/cx/logging/"+name+".cpp" for name in ("logger","format","sinks")]
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/logging.hpp>
#include <cx/logging/sinks.hpp>
#include <iostream>
#include <memory>

CX_TEST("consumer", "structured-log") {
    cx::test::Registry local;
    CX_REQUIRE(local.add_function("domain", "valid", [](cx::test::Context& c) {
        c.check(true, "valid");
    }));
    CX_REQUIRE(local.add_function("domain", "invalid", [](cx::test::Context& c) {
        c.check(false, "domain invariant", cx::test::SourceLocation::current(), "balance mismatch");
    }));
    const auto run = cx::test::Runner{}.run(local);
    CX_REQUIRE(run.passed == 1 && run.failed == 1 && run.skipped == 0);
    cx::logging::Logger logger(cx::logging::Level::trace);
    auto memory = std::make_shared<cx::logging::MemorySink>(1);
    auto stream = std::make_shared<cx::logging::StreamSink>(
        std::cout, cx::logging::Format::json_lines);
    CX_REQUIRE(logger.add_sink(memory).has_value());
    CX_REQUIRE(logger.add_sink(stream).has_value());
    const auto logged = cx::test::log_run_result(logger, run);
    CX_CHECK(!logged.ok() && logged.emitted == 4 && logged.failures.size() == 3);
    for (const auto& failure : logged.failures)
        CX_CHECK(failure.code == cx::logging::ErrorCode::limit);
    CX_CHECK(logger.flush().failures.empty());
    CX_CHECK(memory->snapshot().size() == 1);
    CX_CHECK(run.passed == 1 && run.failed == 1 && run.tests.size() == 2);
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            (root/"cx.toml").write_text(f'''[package]
name="registered-logging-consumer"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,0,result.stdout+result.stderr)
                return json.loads(result.stdout)
            call("lock","--dev")
            report=call("test","--locked","-j2")
            prefix="registered-logging-consumer/unit"
            identity=prefix+"/consumer/structured-log"
            self.assertEqual((report["passed"],report["failed"],report["skipped"]),(1,0,0))
            self.assertEqual(set(report["cases"]),{identity})
            self.assertEqual(report["unitRunners"][prefix]["problem"],"")
            row=report["cases"][identity]["repetitions"][0]
            records=[json.loads(line) for line in row["output"]["stdout"].splitlines()]
            self.assertEqual(len(records),4)
            self.assertEqual(records[0]["category"],"cx.test.run")
            summary={field["name"]:field["value"] for field in records[0]["fields"]}
            self.assertEqual((summary["passed"],summary["failed"]),(1,1))
            cases=[r for r in records if r["category"]=="cx.test.case"]
            self.assertEqual(len(cases),2)
            outcomes={v["case_id"]:v["outcome"] for v in
                      ({f["name"]:f["value"] for f in case["fields"]} for case in cases)}
            self.assertEqual(outcomes,{"domain/valid":"passed","domain/invalid":"failed"})
            diagnostic=[r for r in records if r["category"]=="cx.test.assertion"]
            self.assertEqual(len(diagnostic),1)
            self.assertEqual(diagnostic[0]["message"],"balance mismatch")
            print("actual registered downstream consumer logged nested domain result; partial sink refusal preserved independent four JSONL records in outer test output",flush=True)


    def test_actual_registered_consumer_async_domain_operation(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-async-consumer-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            shutil.copytree(checkout/"support/cx/async",root/"support/cx/async")
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge",
                 "junit_report","tap_report","jsonl_report")]
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/async.hpp>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace std::chrono_literals;

cx::async::Task<void> read_domain_value(cx::async::EventLoop& loop,
                                      std::stop_token stop, bool& destroyed) {
    struct CompletionGuard {
        bool& destroyed;
        ~CompletionGuard() { destroyed = true; }
    } guard{destroyed};
    const auto slept = co_await loop.sleep_for(1ms, stop);
    if (!slept) throw std::runtime_error("domain schedule failed");
    std::ifstream input("balance.txt");
    int value = 0;
    if (!(input >> value)) throw std::runtime_error("invalid domain input");
    std::cout << "balance=" << value;
    if (value != 42) throw std::runtime_error("domain balance mismatch");
}

CX_TEST("consumer", "async-domain") {
    bool destroyed = false;
    cx::test::check_async(cx_test_context, [&](cx::async::EventLoop& loop, std::stop_token stop) {
        return read_domain_value(loop, stop, destroyed);
    });
    CX_CHECK(destroyed);
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            (root/"cx.toml").write_text(f'''[package]
name="registered-async-consumer"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                return json.loads(result.stdout)
            call("lock","--dev")
            prefix="registered-async-consumer/unit"
            identity=prefix+"/consumer/async-domain"
            for value,status in [(42,0),(41,1),(42,0)]:
                (root/"balance.txt").write_text(str(value))
                report=call("test","--locked","--case",identity,"-j2",status=status)
                self.assertEqual((report["passed"],report["failed"],report["skipped"]),
                                 (1-status,status,0))
                self.assertEqual(set(report["cases"]),{identity})
                runner=report["unitRunners"][prefix]
                self.assertEqual(runner["exitCode"],status)
                self.assertEqual(runner["problem"],"")
                row=report["cases"][identity]["repetitions"][0]
                self.assertTrue(row["teardown_completed"])
                self.assertEqual(row["output"]["stdout"],f"balance={value}")
                assertions=[e for e in row["events"] if e["kind"]=="assertion"]
                self.assertTrue(any(e["passed"] and "destroyed" in e["expression"] for e in assertions))
                failures=[e for e in assertions if not e["passed"]]
                self.assertEqual(len(failures),status)
                if status:
                    self.assertIn("domain balance mismatch",failures[0]["message"])
                    self.assertEqual(failures[0]["expression"],"async task completed")
            print("actual registered async source consumer awaited real coroutine; local domain input 42→41→42 produced pass/fail/pass, retained exception assertion and guard cleanup",flush=True)


    def test_actual_registered_consumer_typed_model_table(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-model-consumer-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            shutil.copytree(checkout/"support/cx/model",root/"support/cx/model")
            shutil.copyfile(checkout/"support/cx/model.hpp",root/"support/cx/model.hpp")
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge",
                 "junit_report","tap_report","jsonl_report")]
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/table.hpp>
#include <fstream>
#include <iostream>
#include <iterator>

struct Row {
    int input{};
    int expected{};
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&Row::input>("input"),
                                 cx::model::field<&Row::expected>("expected"));
    }
};

int main(int argc,char** argv) {
    cx::test::Registry registry;
    {
        std::ifstream file("cases.json");
        const std::string text((std::istreambuf_iterator<char>(file)), {});
        const auto parsed = cx::model::impl::json::parse(text);
        if (!parsed) return 3;
        cx::test::ParameterBody<Row> body = [](cx::test::Context& context, const Row& row) {
            std::cout << "input=" << row.input << ",expected=" << row.expected;
            context.check(row.input * 2 == row.expected, "typed row expectation",
                          cx::test::SourceLocation::current(), "model row mismatch");
        };
        const auto registration = cx::test::add_table<Row>(
            registry, "consumer", "table", *parsed, body);
        if (!registration.ok() || registration.registered != 2) return 4;
    } // Parser, original text and JSON values are gone before execution.
    return cx::test::run_main(registry,argc,argv,std::cout,std::cerr);
}
''')
            (root/"cx.toml").write_text(f'''[package]
name="registered-model-consumer"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                return json.loads(result.stdout)
            call("lock","--dev")
            prefix="registered-model-consumer/unit"
            alpha=prefix+"/consumer/table%2Fcase%3A12%3Aname%3A5%3Aalpha"
            beta=prefix+"/consumer/table%2Fcase%3A11%3Aname%3A4%3Abeta"
            def set_cases(expected):
                (root/"cases.json").write_text(json.dumps({
                    "alpha":{"input":2,"expected":4},
                    "beta":{"input":3,"expected":expected}}))
            set_cases(7)
            report=call("test","--locked","-j2",status=1)
            self.assertEqual((report["passed"],report["failed"],report["skipped"]),(1,1,0))
            self.assertEqual(set(report["cases"]),{alpha,beta})
            self.assertEqual(report["unitRunners"][prefix]["problem"],"")
            self.assertEqual(report["cases"][alpha]["repetitions"][0]["output"]["stdout"],
                             "input=2,expected=4")
            row=report["cases"][beta]["repetitions"][0]
            self.assertEqual(row["output"]["stdout"],"input=3,expected=7")
            self.assertTrue(any(e["kind"]=="assertion" and not e["passed"] and
                                e["message"]=="model row mismatch" for e in row["events"]))
            set_cases(6)
            selected=call("test","--locked","--case",beta,"-j2")
            self.assertEqual(set(selected["cases"]),{beta})
            self.assertEqual((selected["passed"],selected["failed"],selected["skipped"]),(1,0,0))
            self.assertEqual(selected["cases"][beta]["repetitions"][0]["output"]["stdout"],
                             "input=3,expected=6")
            print("actual registered source consumer decoded typed model table through SDK JSON, owned rows outlive parser, distinct public case IDs and exact repaired row selection",flush=True)


    def test_actual_registered_consumer_local_process_adapter(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-process-consumer-") as tmp:
            root=Path(tmp)
            for directory in ("test","app","core"):
                shutil.copytree(checkout/"support/cx"/directory,root/"support/cx"/directory)
            shutil.copyfile(checkout/"support/cx/safety.hpp",root/"support/cx/safety.hpp")
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge",
                 "junit_report","tap_report","jsonl_report","process")]
            sources += ["support/cx/app/capture_native.cpp"]
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/process.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

std::string self_executable;

CX_TEST("consumer", "process-report") {
    cx::app::ProcessCommand cmd;
    auto executable = cx::Text::from_utf8(self_executable);
    auto flag = cx::Text::from_utf8("--domain-child");
    auto label = cx::Text::from_utf8("monthly report");
    auto cwd = cx::Path::from_utf8(std::filesystem::absolute("child-data").string());
    CX_REQUIRE(executable.has_value() && flag.has_value() && label.has_value() && cwd.has_value());
    cmd.executable = std::move(*executable);
    cmd.argv.push_back(std::move(*flag));
    cmd.argv.push_back(std::move(*label));
    cmd.cwd = std::move(*cwd);
    cx::app::CaptureOptions options;
    options.deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    auto result = cx::test::capture_process(cmd, options);
    CX_REQUIRE(result.has_value());
    cx::test::ProcessExpectation expected;
    expected.exit_code = 7;
    expected.stdout_bytes = "balance=42";
    expected.stderr_bytes = "monthly report";
    cx::test::check_process(cx_test_context, result, expected);
    CX_CHECK(!result->stdout_truncated && !result->stderr_truncated);
    const auto out = result->stdout_bytes.bytes();
    std::cout.write(reinterpret_cast<const char*>(out.data()), out.size());
    std::cout << ";exit=" << result->status.value;
    const auto err = result->stderr_bytes.bytes();
    std::cerr.write(reinterpret_cast<const char*>(err.data()), err.size());
}

int main(int argc,char** argv) {
    if (argc == 3 && std::string_view(argv[1]) == "--domain-child") {
        std::ifstream file("balance.txt");
        int balance = 0;
        if (!(file >> balance)) return 9;
        std::cout << "balance=" << balance;
        std::cerr << argv[2];
        return balance == 42 ? 7 : 8;
    }
    self_executable = std::filesystem::absolute(argv[0]).string();
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            (root/"cx.toml").write_text(f'''[package]
name="registered-process-consumer"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            (root/"child-data").mkdir()
            # The parent has a conflicting file; only the child's chosen cwd has the intended value.
            (root/"balance.txt").write_text("99")
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                return json.loads(result.stdout)
            call("lock","--dev")
            prefix="registered-process-consumer/unit"
            identity=prefix+"/consumer/process-report"
            for value,child_exit,status in [(42,7,0),(41,8,1),(42,7,0)]:
                (root/"child-data/balance.txt").write_text(str(value))
                report=call("test","--locked","-j2",status=status)
                self.assertEqual((report["passed"],report["failed"],report["skipped"]),
                                 (1-status,status,0))
                self.assertEqual(set(report["cases"]),{identity})
                runner=report["unitRunners"][prefix]
                self.assertEqual(runner["exitCode"],status)
                self.assertEqual(runner["problem"],"")
                row=report["cases"][identity]["repetitions"][0]
                self.assertEqual(row["output"]["stdout"],f"balance={value};exit={child_exit}")
                self.assertEqual(row["output"]["stderr"],"monthly report")
                self.assertTrue(row["setup_completed"] and row["teardown_completed"])
                self.assertEqual((runner["report"]["passed"],runner["report"]["failed"]),(1-status,status))
                self.assertEqual(len(runner["report"]["tests"]),1)
                child=runner["report"]["tests"][0]
                self.assertEqual(child["events"],row["events"])
                checks={e["expression"]:e for e in row["events"] if e["kind"]=="assertion"}
                for expression in ("process completed without cancellation","process exited normally",
                                   "process stderr matches"):
                    self.assertTrue(checks[expression]["passed"])
                    self.assertGreater(checks[expression]["source"]["line"],0)
                failed={e["expression"] for e in row["events"] if e["kind"]=="assertion" and not e["passed"]}
                self.assertEqual(failed,{"process exit code matches","process stdout matches"} if status else set())
            self.assertEqual((root/"balance.txt").read_text(),"99")
            print("actual registered downstream process adapter launched only its own domain child with explicit cwd/argv, expected nonzero exit7 accepted, changed child result8 emitted independent exit/stdout failures, repair passed",flush=True)


    def test_actual_registered_consumer_capnp_typed_record(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-capnp-consumer-") as tmp:
            root=Path(tmp)
            for directory in ("test","model","core"):
                shutil.copytree(checkout/"support/cx"/directory,root/"support/cx"/directory)
            for header in ("model.hpp","safety.hpp"):
                shutil.copyfile(checkout/"support/cx"/header,root/"support/cx"/header)
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge",
                 "junit_report","tap_report","jsonl_report")]
            sources += ["support/cx/model/capnp.cpp"]
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/model/capnp_model.hpp>
#include <fstream>
#include <iostream>
#include <string>

namespace cp = cx::model::capnp;
struct Child {
    std::int32_t score{};
    static constexpr auto cx_capnp() {
        return cp::wire_schema({1,0},
            cp::scalar_field(0,0,cx::model::field<&Child::score>("score").range(0,100)));
    }
};
struct Record {
    std::string name;
    Child child;
    static constexpr auto cx_capnp() {
        return cp::wire_schema({0,2},
            cp::pointer_field(0,0,cx::model::field<&Record::name>("name").length(1,32)),
            cp::pointer_field(1,1,cx::model::field<&Record::child>("child")));
    }
};

CX_TEST("consumer", "capnp-record") {
    std::ifstream data("score.txt");
    int score = 0;
    CX_REQUIRE(static_cast<bool>(data >> score));
    cp::CodecOptions options;
    options.packed = true;
    Record source{"local report", Child{score}};
    auto wire = cp::encode_model(source, options);
    if (!wire) {
        const auto diagnostic = wire.error().json();
        std::cout << diagnostic;
        cx_test_context.check(false, "typed Capnp record encoded",
                              cx::test::SourceLocation::current(), diagnostic);
        return;
    }
    const auto bytes = wire->size();
    CX_REQUIRE(bytes > 0);
    auto decoded = cp::decode_model<Record>(wire->bytes(), options);
    CX_REQUIRE(decoded.has_value());
    wire->clear();
    CX_CHECK(decoded->name == source.name && decoded->child.score == score);
    std::cout << "{\"score\":" << decoded->child.score
              << ",\"wire_bytes\":" << bytes << "}";
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            (root/"cx.toml").write_text(f'''[package]
name="registered-capnp-consumer"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                return json.loads(result.stdout)
            call("lock","--dev")
            prefix="registered-capnp-consumer/unit"
            identity=prefix+"/consumer/capnp-record"
            for score,status in [(42,0),(101,1),(43,0)]:
                (root/"score.txt").write_text(str(score))
                report=call("test","--locked","-j2",status=status)
                self.assertEqual((report["passed"],report["failed"],report["skipped"]),
                                 (1-status,status,0))
                self.assertEqual(set(report["cases"]),{identity})
                runner=report["unitRunners"][prefix]
                self.assertEqual(runner["exitCode"],status)
                self.assertEqual(runner["problem"],"")
                self.assertEqual((runner["report"]["passed"],runner["report"]["failed"]),(1-status,status))
                row=report["cases"][identity]["repetitions"][0]
                self.assertTrue(row["setup_completed"] and row["teardown_completed"])
                self.assertEqual(runner["report"]["tests"][0]["events"],row["events"])
                output=json.loads(row["output"]["stdout"])
                assertions=[e for e in row["events"] if e["kind"]=="assertion"]
                failures=[e for e in assertions if not e["passed"]]
                self.assertEqual(len(failures),status)
                if status:
                    self.assertEqual(output["format"],"cx.model.errors/1")
                    self.assertFalse(output["truncated"])
                    self.assertEqual(len(output["errors"]),1)
                    self.assertEqual(output["errors"][0]["loc"],["child","score"])
                    self.assertEqual(failures[0]["expression"],"typed Capnp record encoded")
                    self.assertEqual(json.loads(failures[0]["message"]),output)
                    self.assertGreater(failures[0]["source"]["line"],0)
                else:
                    self.assertEqual(output["score"],score)
                    self.assertGreater(output["wire_bytes"],0)
                    self.assertTrue(any(e["passed"] and "decoded->name" in e["expression"]
                                        for e in assertions))
            print("actual registered Capnp source consumer encoded/decoded real packed record with owned decoded data; local score42→101→43 passed/failed/passed, structured nested field error and emitted lifecycle/counters retained",flush=True)


    def test_actual_registered_consumer_temporary_fixture_lifecycle(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-temporary-consumer-") as tmp:
            root=Path(tmp)
            for directory in ("test","fs","core"):
                shutil.copytree(checkout/"support/cx"/directory,root/"support/cx"/directory)
            shutil.copyfile(checkout/"support/cx/safety.hpp",root/"support/cx/safety.hpp")
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge",
                 "junit_report","tap_report","jsonl_report","temporary")]
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/temporary.hpp>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <span>
#include <string>

class ReportFixture final : public cx::test::TemporaryFixture {
    cx::Path report_;
    void on_setup(cx::test::Context& c) override {
        std::ifstream input("amount.txt");
        int amount = 0;
        c.require(static_cast<bool>(input >> amount), "fixture domain input read");
        auto& owned = make_file(c, "report");
        report_ = owned.path();
        auto text = std::to_string(amount);
        const auto bytes = std::as_bytes(std::span{text.data(), text.size()});
        auto written = owned.file().write_some(bytes);
        c.require(written.has_value() && *written == bytes.size(), "fixture wrote report bytes");
        c.require(owned.file().flush().has_value(), "fixture flushed report");
        std::cout << "setup:" << amount << "\n";
    }
public:
    explicit ReportFixture(cx::Path parent) : TemporaryFixture(std::move(parent), "domain") {}
    void body(cx::test::Context& c) override {
        std::ifstream report(report_.native());
        int amount = 0;
        c.require(static_cast<bool>(report >> amount), "fixture report readable");
        std::cout << "body:" << amount << "\n";
        c.check(amount == 42, "report amount equals expected",
                cx::test::SourceLocation::current(), "domain report differs");
    }
    void on_teardown(cx::test::Context& c) override {
        c.check(std::filesystem::is_directory(directory().native()), "owned directory alive at teardown");
        std::ifstream report(report_.native());
        int amount = 0;
        c.check(static_cast<bool>(report >> amount), "owned report alive at teardown");
        std::cout << "teardown:" << amount << "\n";
    }
};
int main(int argc,char** argv) {
    auto parent = cx::Path::from_utf8("owned-parent");
    if (!parent) return 3;
    cx::test::Registry registry;
    if (!registry.add({{"consumer","temp-report",cx::test::stable_id("consumer","temp-report"),
                         cx::test::SourceLocation::current(), {}},
                      [path=*parent]() -> std::unique_ptr<cx::test::Fixture> {
                          return std::make_unique<ReportFixture>(path);
                      }})) return 4;
    return cx::test::run_main(registry,argc,argv,std::cout,std::cerr);
}
''')
            (root/"cx.toml").write_text(f'''[package]
name="registered-temporary-consumer"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            parent=root/"owned-parent"
            parent.mkdir()
            (parent/"caller-owned.txt").write_text("retain")
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                return json.loads(result.stdout)
            call("lock","--dev")
            prefix="registered-temporary-consumer/unit"
            identity=prefix+"/consumer/temp-report"
            for amount,status in [(42,0),(41,1),(42,0)]:
                (root/"amount.txt").write_text(str(amount))
                report=call("test","--locked","-j2",status=status)
                self.assertEqual((report["passed"],report["failed"],report["skipped"]),(1-status,status,0))
                self.assertEqual(set(report["cases"]),{identity})
                runner=report["unitRunners"][prefix]
                self.assertEqual(runner["exitCode"],status)
                self.assertEqual(runner["problem"],"")
                self.assertEqual((runner["report"]["passed"],runner["report"]["failed"]),(1-status,status))
                row=report["cases"][identity]["repetitions"][0]
                self.assertTrue(row["setup_completed"] and row["teardown_completed"])
                self.assertEqual(runner["report"]["tests"][0]["events"],row["events"])
                self.assertEqual(row["output"]["stdout"],f"setup:{amount}\nbody:{amount}\nteardown:{amount}\n")
                checks={e["expression"]:e for e in row["events"] if e["kind"]=="assertion"}
                for expression,phase in [("fixture wrote report bytes","setup"),
                                         ("fixture report readable","body"),
                                         ("owned directory alive at teardown","teardown"),
                                         ("owned report alive at teardown","teardown")]:
                    self.assertTrue(checks[expression]["passed"])
                    self.assertEqual(checks[expression]["phase"],phase)
                    self.assertGreater(checks[expression]["source"]["line"],0)
                failures={expression for expression,event in checks.items() if not event["passed"]}
                self.assertEqual(failures,{"report amount equals expected"} if status else set())
                self.assertEqual(sorted(p.name for p in parent.iterdir()),["caller-owned.txt"])
                self.assertEqual((parent/"caller-owned.txt").read_text(),"retain")
            print("actual registered temporary fixture source consumer wrote/read real report through all phases; 42→41→42 pass/fail/pass, cleanup each invocation preserved caller-owned sentinel and exact events/counters",flush=True)


    def test_actual_registered_consumer_ipc_correlation(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-ipc-consumer-") as tmp:
            root=Path(tmp)
            for directory in ("test","ipc","core"):
                shutil.copytree(checkout/"support/cx"/directory,root/"support/cx"/directory)
            shutil.copyfile(checkout/"support/cx/safety.hpp",root/"support/cx/safety.hpp")
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge",
                 "junit_report","tap_report","jsonl_report")]
            sources += ["support/cx/ipc/"+name+".cpp" for name in ("frame","request_state")]
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/ipc/request_state.hpp>
#include <array>
#include <fstream>
#include <iostream>

using namespace cx::ipc;
cx::Buffer value_byte(unsigned value) {
    return cx::Buffer::copy(std::array{std::byte{static_cast<unsigned char>(value)}});
}
unsigned amount(const Frame& frame) {
    return std::to_integer<unsigned>(frame.payload.bytes().front());
}

CX_TEST("consumer", "ipc-correlation") {
    unsigned input = 0;
    std::ifstream file("amount.txt");
    CX_REQUIRE(static_cast<bool>(file >> input) && input < 100);
    RequestState state({3,8,8});
    auto a = state.request(PayloadFormat::bytes, value_byte(5));
    auto b = state.request(PayloadFormat::bytes, value_byte(input));
    auto obsolete = state.request(PayloadFormat::bytes, value_byte(9));
    CX_REQUIRE(a && b && obsolete);
    CX_CHECK(state.pending() == 3 && state.retained() == 3);
    std::cout << "issued:" << a->id << "," << b->id << "," << obsolete->id << "\n";
    auto cancellation = state.cancel(obsolete->id);
    CX_REQUIRE(cancellation && cancellation->id == obsolete->id && cancellation->kind == FrameKind::cancel);
    CX_CHECK(state.pending() == 2 && state.retained() == 2);
    std::cout << "cancelled:" << cancellation->id << "\n";
    FrameDecoder decoder;
    // The caller-owned local application produces only legitimate response frames.
    // No endpoint or transport I/O is involved in this correlation model.
    for (const Frame* request : {&*b,&*a}) {
        Frame answer{FrameKind::response, PayloadFormat::bytes,
                     request->id, value_byte(2 * amount(*request))};
        auto wire = encode_frame(answer);
        CX_REQUIRE(wire.has_value());
        auto frames = decoder.push(wire->bytes());
        CX_REQUIRE(frames && frames->size() == 1);
        auto received = std::move(frames->front());
        CX_CHECK(received.id == request->id && received.kind == FrameKind::response);
        const auto id = received.id;
        const auto value = amount(received);
        CX_REQUIRE(state.accept(std::move(received)) == ReplyStatus::accepted);
        std::cout << "accepted:" << id << "=" << value
                  << ";pending=" << state.pending() << ";bytes=" << state.response_bytes() << "\n";
    }
    CX_REQUIRE(decoder.finish().has_value());
    auto first = state.take(a->id);
    auto second = state.take(b->id);
    CX_REQUIRE(first && second);
    CX_CHECK(first->id == a->id && amount(*first) == 10);
    CX_CHECK(second->id == b->id && amount(*second) == 14);
    CX_CHECK(state.pending() == 0 && state.retained() == 0 && state.response_bytes() == 0);
    state.close();
    CX_CHECK(state.closed() && amount(*first) == 10 && amount(*second) == 2 * input);
    std::cout << "closed:" << state.pending() << "," << state.retained() << "," << state.response_bytes() << "\n";
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            (root/"cx.toml").write_text(f'''[package]
name="registered-ipc-consumer"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                return json.loads(result.stdout)
            call("lock","--dev")
            prefix="registered-ipc-consumer/unit"
            identity=prefix+"/consumer/ipc-correlation"
            for value,status in [(7,0),(8,1),(7,0)]:
                (root/"amount.txt").write_text(str(value))
                report=call("test","--locked","-j2",status=status)
                self.assertEqual((report["passed"],report["failed"],report["skipped"]),(1-status,status,0))
                self.assertEqual(set(report["cases"]),{identity})
                runner=report["unitRunners"][prefix]
                self.assertEqual(runner["exitCode"],status)
                self.assertEqual(runner["problem"],"")
                self.assertEqual((runner["report"]["passed"],runner["report"]["failed"]),(1-status,status))
                row=report["cases"][identity]["repetitions"][0]
                self.assertTrue(row["setup_completed"] and row["teardown_completed"])
                self.assertEqual(runner["report"]["tests"][0]["events"],row["events"])
                self.assertEqual(row["output"]["stdout"],
                    f"issued:1,2,3\ncancelled:3\naccepted:2={2*value};pending=1;bytes=1\n"
                    "accepted:1=10;pending=0;bytes=2\nclosed:0,0,0\n")
                assertions=[e for e in row["events"] if e["kind"]=="assertion"]
                failures=[e for e in assertions if not e["passed"]]
                self.assertEqual(len(failures),status)
                if status:
                    self.assertIn("amount(*second) == 14",failures[0]["expression"])
                    self.assertGreater(failures[0]["source"]["line"],0)
                self.assertTrue(any(e["passed"] and "state.closed()" in e["expression"] for e in assertions))
            print("actual registered local IPC application source consumer encoded/decoded valid replies, reverse correlation and cancellation; true pending/retained/bytes trace, owned replies survive close; domain 7→8→7 pass/fail/pass",flush=True)


    def test_actual_registered_consumer_gpui_headless_state_scheduler(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-gpui-consumer-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"support/cx/gpui").mkdir()
            for header in ("state.hpp","frame_scheduler.hpp"):
                shutil.copyfile(checkout/"support/cx/gpui"/header,root/"support/cx/gpui"/header)
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge",
                 "junit_report","tap_report","jsonl_report")]
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/gpui/state.hpp>
#include <cx/gpui/frame_scheduler.hpp>
#include <fstream>
#include <iostream>
#include <vector>

CX_TEST("consumer", "headless-ui-state") {
    int modified = 0;
    std::ifstream input("amount.txt");
    CX_REQUIRE(static_cast<bool>(input >> modified));
    cx::gpui::State<int> model(0);
    cx::gpui::FrameScheduler scheduler;
    const auto now = cx::gpui::FrameScheduler::TimePoint{};
    std::vector<int> observations;
    auto subscription = model.subscribe([&](const int& value) {
        observations.push_back(value);
        scheduler.request_redraw();
        std::cout << "observe:" << value << ";generation=" << scheduler.generation() << "\n";
    });
    model.set(40);
    auto first = scheduler.begin_frame(now);
    CX_REQUIRE(first.has_value() && first->generation == 1);
    std::cout << "begin:" << first->id << ";generation=" << first->generation << "\n";
    model.set(modified); // Another change while the first ticket is outstanding.
    CX_CHECK(!scheduler.begin_frame(now).has_value());
    CX_REQUIRE(scheduler.complete(*first, true));
    CX_CHECK(scheduler.next_wake(now) == now);
    auto second = scheduler.begin_frame(now);
    CX_REQUIRE(second.has_value() && second->generation == 2);
    std::cout << "begin:" << second->id << ";generation=" << second->generation << "\n";
    CX_REQUIRE(scheduler.complete(*second, false)); // Caller reports failure; scheduler retries.
    CX_CHECK(scheduler.next_wake(now) == now);
    auto retry = scheduler.begin_frame(now);
    CX_REQUIRE(retry.has_value() && retry->generation == 2 && retry->id != second->id);
    std::cout << "retry:" << retry->id << ";generation=" << retry->generation << "\n";
    CX_REQUIRE(scheduler.complete(*retry, true));
    CX_CHECK(!scheduler.next_wake(now).has_value());
    CX_CHECK((observations == std::vector<int>{40, modified}));
    CX_CHECK(model.get() == 42);
    subscription.reset();
    model.set(43);
    CX_CHECK(observations.size() == 2 && scheduler.generation() == 2);
    CX_CHECK(!scheduler.begin_frame(now).has_value());
    scheduler.close();
    CX_CHECK(scheduler.closed() && !scheduler.next_wake(now));
    std::cout << "closed:observations=" << observations.size()
              << ";generation=" << scheduler.generation() << "\n";
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            (root/"cx.toml").write_text(f'''[package]
name="registered-gpui-consumer"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                return json.loads(result.stdout)
            call("lock","--dev")
            prefix="registered-gpui-consumer/unit"
            identity=prefix+"/consumer/headless-ui-state"
            for value,status in [(42,0),(41,1),(42,0)]:
                (root/"amount.txt").write_text(str(value))
                report=call("test","--locked","-j2",status=status)
                self.assertEqual((report["passed"],report["failed"],report["skipped"]),(1-status,status,0))
                self.assertEqual(set(report["cases"]),{identity})
                runner=report["unitRunners"][prefix]
                self.assertEqual(runner["exitCode"],status)
                self.assertEqual(runner["problem"],"")
                self.assertEqual((runner["report"]["passed"],runner["report"]["failed"]),(1-status,status))
                row=report["cases"][identity]["repetitions"][0]
                self.assertTrue(row["setup_completed"] and row["teardown_completed"])
                self.assertEqual(runner["report"]["tests"][0]["events"],row["events"])
                self.assertEqual(row["output"]["stdout"],
                    f"observe:40;generation=1\nbegin:1;generation=1\nobserve:{value};generation=2\n"
                    "begin:2;generation=2\nretry:3;generation=2\nclosed:observations=2;generation=2\n")
                assertions=[e for e in row["events"] if e["kind"]=="assertion"]
                failures=[e for e in assertions if not e["passed"]]
                self.assertEqual(len(failures),status)
                if status:
                    self.assertEqual(failures[0]["expression"],"model.get() == 42")
                    self.assertGreater(failures[0]["source"]["line"],0)
                self.assertTrue(any(e["passed"] and "scheduler.closed()" in e["expression"]
                                    for e in assertions))
            print("actual registered headless GPUI consumer composed State subscription and FrameScheduler, newer redraw survives prior ticket, failed ticket retries, unsubscribe/close trace counts; domain42→41→42 pass/fail/pass",flush=True)


    def test_actual_registered_consumer_http_delivery_boundary(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-http-consumer-") as tmp:
            root=Path(tmp)
            for directory in ("test","http","net","core"):
                shutil.copytree(checkout/"support/cx"/directory,root/"support/cx"/directory)
            shutil.copyfile(checkout/"support/cx/safety.hpp",root/"support/cx/safety.hpp")
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge",
                 "junit_report","tap_report","jsonl_report")]
            sources += ["support/cx/http/"+name+".cpp" for name in
                        ("router_impl","headers_impl","response_completion")]
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/http/router.hpp>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace cx::http;
CX_TEST("consumer", "http-delivery") {
    std::ifstream input("amount.txt");
    std::string amount;
    CX_REQUIRE(static_cast<bool>(input >> amount));
    Router router;
    int requests = 0;
    std::vector<std::string> delivered;
    std::weak_ptr<const std::string> retained;
    CX_REQUIRE(router.post("/reports/:amount", [&](const Request&, RouteParams params) {
        ++requests;
        auto owned = std::make_shared<const std::string>(params.at("amount"));
        retained = owned;
        Response res;
        res.status = 201;
        for (unsigned char ch : *owned) res.body.push_back(static_cast<std::byte>(ch));
        res.completion = ResponseCompletion::own([&, owned] {
            delivered.push_back(*owned);
            std::cout << "delivered:" << *owned << "\n";
        });
        return res;
    }).has_value());
    Request req;
    req.method = "POST";
    req.target = "/reports/" + amount;
    auto abandoned = router.dispatch(req);
    CX_REQUIRE(abandoned.status == 201);
    CX_CHECK(requests == 1 && delivered.empty() && !retained.expired());
    {
        ResponseDelivery incomplete(abandoned.completion);
        // Explicit caller's incomplete local delivery scope ends without completion.
    }
    CX_CHECK(abandoned.completion.status() == CompletionStatus::cancelled);
    CX_CHECK(delivered.empty() && retained.expired());
    std::cout << "cancelled:requests=" << requests << ";delivered=" << delivered.size() << "\n";
    auto response = router.dispatch(req);
    CX_REQUIRE(response.status == 201);
    CX_CHECK(requests == 2 && delivered.empty() && !retained.expired());
    std::string body;
    for (auto byte : response.body) body.push_back(static_cast<char>(byte));
    CX_CHECK(body == amount);
    CX_CHECK(body == "42");
    auto copy = response.completion;
    {
        ResponseDelivery complete(response.completion);
        CX_REQUIRE(complete.complete());
        CX_CHECK(!copy.complete());
    }
    CX_CHECK(copy.status() == CompletionStatus::completed);
    CX_CHECK(delivered.size() == 1 && delivered.front() == amount && retained.expired());
    req.method = "DELETE";
    auto rejected = router.dispatch(req);
    CX_CHECK(rejected.status == 405 && !rejected.completion && requests == 2);
    const auto allow = rejected.headers.first("allow");
    CX_REQUIRE(allow && *allow == "POST");
    std::cout << "closed:requests=" << requests << ";delivered=" << delivered.size()
              << ";rejected=" << rejected.status << ";allow=" << *allow << "\n";
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            (root/"cx.toml").write_text(f'''[package]
name="registered-http-consumer"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                return json.loads(result.stdout)
            call("lock","--dev")
            prefix="registered-http-consumer/unit"
            identity=prefix+"/consumer/http-delivery"
            for value,status in [(42,0),(41,1),(42,0)]:
                (root/"amount.txt").write_text(str(value))
                report=call("test","--locked","-j2",status=status)
                self.assertEqual((report["passed"],report["failed"],report["skipped"]),(1-status,status,0))
                self.assertEqual(set(report["cases"]),{identity})
                runner=report["unitRunners"][prefix]
                self.assertEqual(runner["exitCode"],status)
                self.assertEqual(runner["problem"],"")
                self.assertEqual((runner["report"]["passed"],runner["report"]["failed"]),(1-status,status))
                row=report["cases"][identity]["repetitions"][0]
                self.assertTrue(row["setup_completed"] and row["teardown_completed"])
                self.assertEqual(runner["report"]["tests"][0]["events"],row["events"])
                self.assertEqual(row["output"]["stdout"],f"cancelled:requests=1;delivered=0\n"
                    f"delivered:{value}\nclosed:requests=2;delivered=1;rejected=405;allow=POST\n")
                checks={e["expression"]:e for e in row["events"] if e["kind"]=="assertion"}
                failed={expression for expression,event in checks.items() if not event["passed"]}
                self.assertEqual(failed,{'body == "42"'} if status else set())
                for expression in ("complete.complete()","!copy.complete()",
                                   "copy.status() == CompletionStatus::completed"):
                    self.assertTrue(checks[expression]["passed"])
                    self.assertGreater(checks[expression]["source"]["line"],0)
            print("actual registered HTTP source consumer used local Router and one-shot ResponseDelivery; incomplete cancels and releases owner, complete invokes once, method mismatch no callback; real counters/trace and domain42→41→42 pass/fail/pass",flush=True)


    def test_actual_registered_consumer_property_failure_replay(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-property-consumer-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge",
                 "junit_report","tap_report","jsonl_report")]
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/property.hpp>
#include <array>
#include <fstream>
#include <iostream>
#include <vector>

CX_TEST("consumer", "property-replay") {
    int ceiling = 0;
    std::ifstream fixture("ceiling.txt");
    CX_REQUIRE(static_cast<bool>(fixture >> ceiling));
    std::vector<int> generated;
    std::size_t predicates = 0, shrinks = 0, descriptions = 0;
    cx::test::PropertyOptions options;
    options.seed = 77;
    options.trials = 4;
    options.max_shrinks = 32;
    cx::test::check_property(cx_test_context,
        [&](cx::test::PropertyRandom& random, std::size_t) {
            const int value = 10 + static_cast<int>(random.below(8));
            generated.push_back(value);
            return value;
        },
        [&](int value) { ++predicates; return value <= ceiling; },
        options,
        [&](int value) { ++shrinks; return std::array{value - 1}; },
        [&](int value) { ++descriptions; return std::to_string(value); });
    std::cout << "{\"generated\":[";
    for (std::size_t i = 0; i < generated.size(); ++i) {
        if (i) std::cout << ",";
        std::cout << generated[i];
    }
    std::cout << "],\"predicates\":" << predicates << ",\"shrinks\":" << shrinks
              << ",\"descriptions\":" << descriptions << "}";
    CX_CHECK(!generated.empty());
    CX_CHECK(predicates >= generated.size());
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            (root/"cx.toml").write_text(f'''[package]
name="registered-property-consumer"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                return json.loads(result.stdout)
            call("lock","--dev")
            prefix="registered-property-consumer/unit"
            identity=prefix+"/consumer/property-replay"
            successes=[]
            replays=[]
            for ceiling,status in [(20,0),(5,1),(5,1),(20,0)]:
                (root/"ceiling.txt").write_text(str(ceiling))
                report=call("test","--locked","-j2",status=status)
                self.assertEqual((report["passed"],report["failed"],report["skipped"]),(1-status,status,0))
                self.assertEqual(set(report["cases"]),{identity})
                runner=report["unitRunners"][prefix]
                self.assertEqual(runner["exitCode"],status)
                self.assertEqual(runner["problem"],"")
                self.assertEqual((runner["report"]["passed"],runner["report"]["failed"]),(1-status,status))
                row=report["cases"][identity]["repetitions"][0]
                self.assertTrue(row["setup_completed"] and row["teardown_completed"])
                self.assertEqual(runner["report"]["tests"][0]["events"],row["events"])
                trace=json.loads(row["output"]["stdout"])
                self.assertTrue(all(10<=sample<=17 for sample in trace["generated"]))
                assertions=[e for e in row["events"] if e["kind"]=="assertion"]
                failures=[e for e in assertions if not e["passed"]]
                self.assertEqual(len(failures),status)
                if status:
                    self.assertEqual(len(trace["generated"]),1)
                    attempts=trace["generated"][0]-5
                    self.assertEqual((trace["predicates"],trace["shrinks"],trace["descriptions"]),
                                     (1+attempts,attempts,1))
                    event=failures[0]
                    self.assertEqual(event["expression"],"property")
                    self.assertEqual(event["message"],
                        f"seed=77 trial=0 shrink_attempts={attempts} counterexample=6")
                    self.assertGreater(event["source"]["line"],0)
                    replays.append((trace,event))
                else:
                    self.assertEqual((len(trace["generated"]),trace["predicates"],trace["shrinks"],
                                      trace["descriptions"]),(4,4,0,0))
                    successes.append(trace)
            self.assertEqual(successes[0],successes[1])
            self.assertEqual(replays[0],replays[1])
            self.assertEqual(successes[0]["generated"][0],replays[0][0]["generated"][0])
            print("actual registered property consumer performed four seeded successful trials; repeated failing domain configuration shrank to counterexample6 with exact regenerated trace/assertion replay and callback counts, repaired input passed",flush=True)


    def test_actual_registered_consumer_parallel_event_replay(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-parallel-consumer-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge",
                 "junit_report","tap_report","jsonl_report","parallel")]
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/test/parallel.hpp>
#include <cx/test/event_listener.hpp>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <iostream>
#include <mutex>
#include <thread>
#include <vector>

class ReplayTrace final : public cx::test::EventListener {
    const std::thread::id caller_ = std::this_thread::get_id();
public:
    bool caller_thread = true;
    unsigned starts = 0, failures = 0, ends = 0;
    void on_start(const cx::test::TestInfo& info, std::size_t) override {
        caller_thread &= std::this_thread::get_id() == caller_;
        ++starts;
        std::cout << "start:" << info.name << "\n";
    }
    void on_failure(const cx::test::TestInfo& info, std::size_t,
                    const cx::test::Event& event) override {
        caller_thread &= std::this_thread::get_id() == caller_;
        ++failures;
        std::cout << "failure:" << info.name << ":" << event.message << "\n";
    }
    void on_end(const cx::test::TestResult& result) override {
        caller_thread &= std::this_thread::get_id() == caller_;
        ++ends;
        std::cout << "end:" << result.info.name << ":"
                  << (result.status == cx::test::Status::failed ? "failed" : "passed") << "\n";
    }
};

CX_TEST("consumer", "parallel-event-replay") {
    int amount = 0;
    std::ifstream fixture("amount.txt");
    CX_REQUIRE(static_cast<bool>(fixture >> amount));
    cx::test::Registry local;
    std::mutex mutex;
    std::condition_variable changed;
    bool a_entered = false, b_finished = false;
    std::vector<std::string> order;
    std::thread::id a_worker, b_worker;
    CX_REQUIRE(local.add_function("domain", "a", [&](cx::test::Context& c) {
        std::unique_lock lock(mutex);
        a_worker = std::this_thread::get_id();
        a_entered = true;
        changed.notify_all();
        c.require(changed.wait_for(lock, std::chrono::seconds(5), [&] { return b_finished; }),
                  "parallel worker b finished");
        order.push_back("a");
    }));
    CX_REQUIRE(local.add_function("domain", "b", [&](cx::test::Context& c) {
        std::unique_lock lock(mutex);
        b_worker = std::this_thread::get_id();
        c.require(changed.wait_for(lock, std::chrono::seconds(5), [&] { return a_entered; }),
                  "parallel worker a entered");
        c.check(amount == 42, "domain amount equals expected",
                cx::test::SourceLocation::current(), "domain mismatch");
        order.push_back("b");
        b_finished = true;
        changed.notify_all();
    }));
    // Worker bodies deliberately do not write global streams or use a live listener.
    const auto result = cx::test::ParallelRunner(2).run(local);
    CX_REQUIRE(result.tests.size() == 2);
    CX_CHECK((order == std::vector<std::string>{"b","a"}));
    CX_CHECK(a_worker != b_worker);
    CX_CHECK(result.tests[0].info.name == "a" && result.tests[1].info.name == "b");
    for (const auto& test : result.tests)
        CX_CHECK(test.setup_completed && test.teardown_completed);
    std::cout << "body-order:" << order[0] << "," << order[1] << "\n";
    ReplayTrace listener;
    cx::test::notify_results(result, listener);
    CX_CHECK(listener.caller_thread && listener.starts == 2 && listener.ends == 2);
    CX_CHECK(listener.failures == result.failed);
    std::cout << "replayed:starts=" << listener.starts << ";failures=" << listener.failures
              << ";ends=" << listener.ends << "\n";
    CX_CHECK(result.ok());
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            (root/"cx.toml").write_text(f'''[package]
name="registered-parallel-consumer"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                return json.loads(result.stdout)
            call("lock","--dev")
            prefix="registered-parallel-consumer/unit"
            identity=prefix+"/consumer/parallel-event-replay"
            for amount,status in [(42,0),(41,1),(42,0)]:
                (root/"amount.txt").write_text(str(amount))
                report=call("test","--locked","-j2",status=status)
                self.assertEqual((report["passed"],report["failed"],report["skipped"]),(1-status,status,0))
                self.assertEqual(set(report["cases"]),{identity})
                runner=report["unitRunners"][prefix]
                self.assertEqual(runner["exitCode"],status)
                self.assertEqual(runner["problem"],"")
                self.assertEqual((runner["report"]["passed"],runner["report"]["failed"]),(1-status,status))
                row=report["cases"][identity]["repetitions"][0]
                self.assertTrue(row["setup_completed"] and row["teardown_completed"])
                self.assertEqual(runner["report"]["tests"][0]["events"],row["events"])
                trace="body-order:b,a\nstart:a\nend:a:passed\nstart:b\n"
                if status:
                    trace+="failure:b:domain mismatch\nend:b:failed\n"
                else:
                    trace+="end:b:passed\n"
                trace+=f"replayed:starts=2;failures={status};ends=2\n"
                self.assertEqual(row["output"]["stdout"],trace)
                checks={e["expression"]:e for e in row["events"] if e["kind"]=="assertion"}
                failures={expression for expression,event in checks.items() if not event["passed"]}
                self.assertEqual(failures,{"result.ok()"} if status else set())
                for expression in ("a_worker != b_worker","listener.failures == result.failed",
                                   "listener.caller_thread && listener.starts == 2 && listener.ends == 2"):
                    self.assertTrue(checks[expression]["passed"])
                    self.assertGreater(checks[expression]["source"]["line"],0)
            print("actual registered downstream parallel consumer executed two overlapping worker bodies b,a while post-completion caller listener replayed a,b with exact failure/start/end counters; domain42→41→42 pass/fail/pass",flush=True)


    def test_actual_registered_consumer_ci_junit_artifact(self):
        import xml.etree.ElementTree as ET
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-junit-consumer-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge",
                 "junit_report","tap_report","jsonl_report")]
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <fstream>
#include <iostream>
CX_TEST("report & domain", "valid") {
    std::cout << "verified <value>";
    CX_CHECK(true);
}
CX_TEST("report & domain", "invalid") {
    std::ifstream input("amount.txt");
    int amount = 0;
    CX_REQUIRE(static_cast<bool>(input >> amount));
    std::cout << "amount=" << amount;
    std::cerr << "expected <42> & actual " << amount;
    cx_test_context.check(amount == 42, "domain amount equals expected",
        cx::test::SourceLocation::current(), "amount <42> & mismatch");
}
CX_TEST("report & domain", "optional") {
    CX_SKIP("optional & unavailable");
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            (root/"amount.txt").write_text("41")
            (root/"cx.toml").write_text(f'''[package]
name="registered-junit-consumer"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                return json.loads(result.stdout)
            call("lock","--dev")
            prefix="registered-junit-consumer/unit"
            report=call("test","--locked","-j2",status=1)
            self.assertEqual((report["passed"],report["failed"],report["skipped"]),(1,1,1))
            runner=report["unitRunners"][prefix]
            self.assertEqual(runner["exitCode"],1)
            self.assertEqual(runner["problem"],"")
            self.assertEqual((runner["report"]["passed"],runner["report"]["failed"],
                              runner["report"]["skipped"]),(1,1,1))
            by_name={test["info"]["name"]:test for test in runner["report"]["tests"]}
            self.assertEqual(set(by_name),{"valid","invalid","optional"})
            for child in by_name.values():
                row=report["cases"][prefix+"/"+child["info"]["id"]]["repetitions"][0]
                self.assertTrue(row["setup_completed"] and row["teardown_completed"])
                self.assertEqual(child["events"],row["events"])
            failure=next(e for e in by_name["invalid"]["events"]
                         if e["kind"]=="assertion" and not e["passed"])
            self.assertGreater(failure["source"]["line"],0)
            self.assertEqual(failure["message"],"amount <42> & mismatch")
            # Real second invocation of the same built runner, with independent XML format.
            # Preserve nonzero exit and artifact concurrently, as a CI job would.
            output=root/"report.xml"
            with output.open("wb") as stream:
                direct=subprocess.run([runner["program"],"--format","junit-suites","--capture-output"],
                                      cwd=root,stdout=stream,stderr=subprocess.PIPE,timeout=60)
            self.assertEqual(direct.returncode,1,direct.stderr.decode(errors="replace"))
            tree=ET.parse(output).getroot()
            self.assertEqual(tree.tag,"testsuites")
            self.assertEqual((tree.get("tests"),tree.get("failures"),tree.get("skipped"),
                              tree.get("errors")),("3","1","1","0"))
            suites=tree.findall("testsuite")
            self.assertEqual(len(suites),1)
            cases={case.get("name"):case for case in suites[0].findall("testcase")}
            self.assertEqual(set(cases),set(by_name))
            self.assertEqual(len(suites[0].findall("testcase")),3)
            for name,case in cases.items():
                self.assertEqual(case.get("classname"),by_name[name]["info"]["suite"])
                self.assertEqual(case.findtext("system-out",""),by_name[name]["output"]["stdout"])
                self.assertEqual(case.findtext("system-err",""),by_name[name]["output"]["stderr"])
                self.assertEqual(case.find("failure") is not None,by_name[name]["status"]=="failed")
                self.assertEqual(case.find("skipped") is not None,by_name[name]["status"]=="skipped")
            invalid=cases["invalid"].find("failure")
            self.assertEqual(invalid.get("message"),failure["message"])
            self.assertIn(f":{failure['source']['line']}: {failure['message']}",invalid.text)
            self.assertEqual(cases["optional"].find("skipped").get("message"),"optional & unavailable")
            print("actual registered mixed JSON suite and direct same-built-runner junit-suites artifact both exit1; real XML parser verified unique names, escaped failure/source, skip, separate output, matching logical counters and status",flush=True)
            print(output.read_text(),flush=True)


    def test_actual_registered_consumer_named_module_dependency_updates(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-module-consumer-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            (root/"domain").mkdir()
            (root/"registered").mkdir()
            (root/"cx.toml").write_text('''[workspace]
default="registered"
[workspace.members]
registered="registered"
domain="domain"
''')
            (root/"domain/cx.toml").write_text('''[package]
name="domain"
cpp=29
exports=["fixture.domain"]
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="static"
output="libdomain.a"
modules=true
sources=["domain/domain.cppm","domain/domain_impl.cpp"]
[native.module-interfaces]
"domain/domain.cppm"="PUBLIC"
''')
            interface=root/"domain/domain.cppm"
            implementation=root/"domain/domain_impl.cpp"
            def write_module(base,offset):
                interface.write_text(f"export module fixture.domain;\nexport int base_value();\n"
                                     f"export inline constexpr int offset={offset};\n")
                implementation.write_text(f"module fixture.domain;\nint base_value(){{return {base};}}\n")
            write_module(40,2)
            (root/"registered/units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <iostream>
import fixture.domain;

CX_TEST("consumer", "module-domain") {
    const int base = base_value();
    const int total = base + offset;
    std::cout << "base=" << base << ";offset=" << offset << ";total=" << total;
    CX_CHECK(total == 42);
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            sources=["registered/units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge",
                 "junit_report","tap_report","jsonl_report")]
            (root/"registered/cx.toml").write_text(f'''[package]
name="registered"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[dependencies]
domain="workspace"
[native]
kind="test"
label="unit"
modules=true
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                return json.loads(result.stdout)
            call("lock","--dev","-p","registered")
            prefix="registered/unit"
            identity=prefix+"/consumer/module-domain"
            for base,adjustment,status,change in [(40,2,0,"initial"),(39,2,1,"implementation"),(39,3,0,"interface")]:
                if change=="implementation":
                    implementation.write_text(f"module fixture.domain;\nint base_value(){{return {base};}}\n")
                elif change=="interface":
                    interface.write_text(f"export module fixture.domain;\nexport int base_value();\n"
                                         f"export inline constexpr int offset={adjustment};\n")
                report=call("test","-p","registered","--locked","--affected","-j2",status=status)
                self.assertEqual((report["passed"],report["failed"],report["skipped"]),(1-status,status,0))
                self.assertEqual(set(report["cases"]),{identity})
                runner=report["unitRunners"][prefix]
                self.assertEqual(runner["exitCode"],status)
                self.assertEqual(runner["problem"],"")
                self.assertEqual((runner["report"]["passed"],runner["report"]["failed"]),(1-status,status))
                row=report["cases"][identity]["repetitions"][0]
                self.assertTrue(row["setup_completed"] and row["teardown_completed"])
                self.assertEqual(runner["report"]["tests"][0]["events"],row["events"])
                self.assertEqual(row["output"]["stdout"],f"base={base};offset={adjustment};total={base+adjustment}")
                checks=[e for e in row["events"] if e["kind"]=="assertion" and e["expression"]=="total == 42"]
                self.assertEqual(len(checks),1)
                self.assertEqual(checks[0]["passed"],status==0)
                self.assertGreater(checks[0]["source"]["line"],0)
            print("actual named C++29 module static producer and registered consumer observed implementation-only 40→39 and then exported constexpr offset2→3; total42→41→42 pass/fail/pass with actual report events and lifecycle",flush=True)


    def test_actual_registered_consumer_cpu_tensor_step(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-tensor-consumer-") as tmp:
            root=Path(tmp)
            for directory in ("test","core"):
                shutil.copytree(checkout/"support/cx"/directory,root/"support/cx"/directory)
            shutil.copyfile(checkout/"support/cx/safety.hpp",root/"support/cx/safety.hpp")
            tensor_sources=("layout","tensor","activation","activation_backward","ops")
            (root/"support/cx/tensor").mkdir()
            for name in tensor_sources:
                for ext in (".hpp",".cpp"):
                    shutil.copyfile(checkout/"support/cx/tensor"/(name+ext),
                                    root/"support/cx/tensor"/(name+ext))
            shutil.copyfile(checkout/"support/cx/tensor/cpu_detail.hpp",root/"support/cx/tensor/cpu_detail.hpp")
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge",
                 "junit_report","tap_report","jsonl_report")]
            sources += ["support/cx/tensor/"+name+".cpp" for name in tensor_sources]
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/tensor/activation_backward.hpp>
#include <cx/tensor/ops.hpp>
#include <array>
#include <fstream>
#include <iostream>

using namespace cx::tensor;
float read(cx::test::Context& c, const Tensor& tensor, std::size_t index) {
    auto value = read_f32(tensor.view(), std::array{index});
    c.require(value.has_value(), "CPU tensor element read");
    return *value;
}
CX_TEST("consumer", "cpu-tensor-step") {
    float supplied = 0;
    std::ifstream fixture("upstream.txt");
    CX_REQUIRE(static_cast<bool>(fixture >> supplied));
    auto parameter = Tensor::allocate(DType::f32, {2});
    auto upstream = Tensor::allocate(DType::f32, {2});
    CX_REQUIRE(parameter && upstream);
    CX_REQUIRE(write_f32(parameter->view(), std::array<std::size_t,1>{0}, -2).has_value());
    CX_REQUIRE(write_f32(parameter->view(), std::array<std::size_t,1>{1}, 3).has_value());
    CX_REQUIRE(write_f32(upstream->view(), std::array<std::size_t,1>{0}, 5).has_value());
    CX_REQUIRE(write_f32(upstream->view(), std::array<std::size_t,1>{1}, supplied).has_value());
    auto forward = activate(parameter->view(), ActivationOp::relu);
    auto gradient = activation_backward(parameter->view(), upstream->view(), ActivationOp::relu);
    CX_REQUIRE(forward && gradient);
    auto scaled = scale(gradient->view(), 0.25f);
    CX_REQUIRE(scaled.has_value());
    auto updated = binary(BinaryOp::sub, parameter->view(), scaled->view());
    CX_REQUIRE(updated.has_value());
    const auto a = read(cx_test_context,*forward,0), b = read(cx_test_context,*forward,1);
    const auto g0 = read(cx_test_context,*gradient,0), g1 = read(cx_test_context,*gradient,1);
    const auto w0 = read(cx_test_context,*updated,0), w1 = read(cx_test_context,*updated,1);
    CX_CHECK(a == 0 && b == 3);
    CX_CHECK(g0 == 0 && g1 == supplied);
    CX_CHECK(w0 == -2 && w1 == 3 - 0.25f * supplied);
    CX_CHECK(w1 == 2);
    CX_CHECK(read(cx_test_context,*parameter,0) == -2 && read(cx_test_context,*parameter,1) == 3);
    CX_CHECK(updated->dtype() == DType::f32 && updated->shape() == parameter->shape());
    const auto bytes = updated->view().storage.size();
    CX_CHECK(bytes == 2 * sizeof(float));
    std::cout << "forward=" << a << "," << b << ";gradient=" << g0 << "," << g1
              << ";updated=" << w0 << "," << w1 << ";bytes=" << bytes;
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            (root/"cx.toml").write_text(f'''[package]
name="registered-tensor-consumer"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                return json.loads(result.stdout)
            call("lock","--dev")
            prefix="registered-tensor-consumer/unit"
            identity=prefix+"/consumer/cpu-tensor-step"
            for upstream,expected,status in [(4,2,0),(8,1,1),(4,2,0)]:
                (root/"upstream.txt").write_text(str(upstream))
                report=call("test","--locked","-j2",status=status)
                self.assertEqual((report["passed"],report["failed"],report["skipped"]),(1-status,status,0))
                self.assertEqual(set(report["cases"]),{identity})
                runner=report["unitRunners"][prefix]
                self.assertEqual(runner["exitCode"],status)
                self.assertEqual(runner["problem"],"")
                self.assertEqual((runner["report"]["passed"],runner["report"]["failed"]),(1-status,status))
                row=report["cases"][identity]["repetitions"][0]
                self.assertTrue(row["setup_completed"] and row["teardown_completed"])
                self.assertEqual(runner["report"]["tests"][0]["events"],row["events"])
                self.assertEqual(row["output"]["stdout"],
                                 f"forward=0,3;gradient=0,{upstream};updated=-2,{expected};bytes=8")
                checks={e["expression"]:e for e in row["events"] if e["kind"]=="assertion"}
                failed={expression for expression,event in checks.items() if not event["passed"]}
                self.assertEqual(failed,{"w1 == 2"} if status else set())
                for expression in ("a == 0 && b == 3","g0 == 0 && g1 == supplied",
                                   "w0 == -2 && w1 == 3 - 0.25f * supplied","bytes == 2 * sizeof(float)"):
                    self.assertTrue(checks[expression]["passed"])
                    self.assertGreater(checks[expression]["source"]["line"],0)
            print("actual registered CPU tensor source consumer composed ReLU forward, VJP backward and explicit gradient step with actual shape/storage values and immutable input; upstream4→8→4 pass/fail/pass",flush=True)


    def test_actual_registered_consumer_local_file_publication(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-filetransaction-consumer-") as tmp:
            root=Path(tmp)
            for directory in ("test","fs","core"):
                shutil.copytree(checkout/"support/cx"/directory,root/"support/cx"/directory)
            shutil.copyfile(checkout/"support/cx/safety.hpp",root/"support/cx/safety.hpp")
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge",
                 "junit_report","tap_report","jsonl_report")]
            sources += ["support/cx/fs/"+name+".cpp" for name in ("file_transaction","atomic_native")]
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cx/fs/file_transaction.hpp>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

std::string read_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), {});
}

CX_TEST("consumer", "file-publication") {
    using namespace cx::fs;
    int value = 0;
    std::ifstream input("amount.txt");
    CX_REQUIRE(static_cast<bool>(input >> value));
    auto a = cx::Path::from_utf8("published/report.txt");
    auto b = cx::Path::from_utf8("published/summary.txt");
    CX_REQUIRE(a && b);
    const auto previous_a = read_file(a->native());
    const auto previous_b = read_file(b->native());
    const auto next_a = "report:" + std::to_string(value);
    const auto next_b = "summary:" + std::to_string(value);
    FileTransaction tx;
    CX_REQUIRE(tx.add(*a, std::string_view(next_a)).has_value());
    CX_REQUIRE(tx.add(*b, std::string_view(next_b)).has_value());
    auto prepared = tx.prepare();
    CX_REQUIRE(prepared && prepared->prepared_count == 2 && prepared->committed_count == 0);
    CX_CHECK(read_file(a->native()) == previous_a && read_file(b->native()) == previous_b);
    CX_REQUIRE(prepared->entries.size() == 2);
    CX_REQUIRE(prepared->entries[0].staging_path && prepared->entries[1].staging_path);
    CX_CHECK(read_file(prepared->entries[0].staging_path->native()) == next_a);
    CX_CHECK(read_file(prepared->entries[1].staging_path->native()) == next_b);
    CX_CHECK(prepared->entries[0].staged_bytes == next_a.size());
    CX_CHECK(prepared->entries[1].staged_bytes == next_b.size());
    std::cout << "prepared=" << prepared->prepared_count
              << ";committed=" << prepared->committed_count << "\n";
    const bool approve = value >= 42;
    auto final = approve ? tx.commit() : tx.cancel();
    CX_REQUIRE(final && final->cleanup_failure_count == 0);
    CX_CHECK(final->committed_count == (approve ? 2 : 0));
    CX_CHECK(final->uncommitted_count == (approve ? 0 : 2));
    CX_CHECK(final->cleaned_temp_count == (approve ? 0 : 2));
    CX_CHECK(final->state == (approve ? TransactionState::committed : TransactionState::cancelled));
    for (const auto& entry : final->entries) {
        CX_CHECK(entry.status == (approve ? TransactionEntryStatus::committed : TransactionEntryStatus::cancelled));
        CX_REQUIRE(entry.staging_path.has_value());
        CX_CHECK(!std::filesystem::exists(entry.staging_path->native()));
    }
    CX_CHECK(read_file(a->native()) == (approve ? next_a : previous_a));
    CX_CHECK(read_file(b->native()) == (approve ? next_b : previous_b));
    std::cout << "committed=" << final->committed_count << ";uncommitted=" << final->uncommitted_count
              << ";cleaned=" << final->cleaned_temp_count << "\n";
    CX_CHECK(approve);
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            (root/"cx.toml").write_text(f'''[package]
name="registered-filetransaction-consumer"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
label="unit"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
''')
            output=root/"published"
            output.mkdir()
            (output/"report.txt").write_text("report:old")
            (output/"summary.txt").write_text("summary:old")
            (output/"caller.txt").write_text("retain")
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                return json.loads(result.stdout)
            call("lock","--dev")
            prefix="registered-filetransaction-consumer/unit"
            identity=prefix+"/consumer/file-publication"
            for value,published,status in [(42,42,0),(41,42,1),(43,43,0)]:
                (root/"amount.txt").write_text(str(value))
                report=call("test","--locked","-j2",status=status)
                self.assertEqual((report["passed"],report["failed"],report["skipped"]),(1-status,status,0))
                self.assertEqual(set(report["cases"]),{identity})
                runner=report["unitRunners"][prefix]
                self.assertEqual(runner["exitCode"],status)
                self.assertEqual(runner["problem"],"")
                self.assertEqual((runner["report"]["passed"],runner["report"]["failed"]),(1-status,status))
                row=report["cases"][identity]["repetitions"][0]
                self.assertTrue(row["setup_completed"] and row["teardown_completed"])
                self.assertEqual(runner["report"]["tests"][0]["events"],row["events"])
                self.assertEqual(row["output"]["stdout"],"prepared=2;committed=0\n"+
                                 ("committed=0;uncommitted=2;cleaned=2\n" if status else
                                  "committed=2;uncommitted=0;cleaned=0\n"))
                checks=[e for e in row["events"] if e["kind"]=="assertion"]
                failures=[e for e in checks if not e["passed"]]
                self.assertEqual([e["expression"] for e in failures],["approve"] if status else [])
                self.assertTrue(any(e["passed"] and "cleanup_failure_count" in e["expression"]
                                    and e["source"]["line"]>0 for e in checks))
                self.assertEqual((output/"report.txt").read_text(),f"report:{published}")
                self.assertEqual((output/"summary.txt").read_text(),f"summary:{published}")
                self.assertEqual((output/"caller.txt").read_text(),"retain")
                self.assertEqual(sorted(p.name for p in output.iterdir()),["caller.txt","report.txt","summary.txt"])
            print("actual registered local publication consumer staged two real files, approved commit42, declined41 cancels without replacing42, repaired commit43; transaction counters/lifecycle and external directory state checked",flush=True)


    def test_actual_registered_consumer_child_environment(self):
        import os
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-environment-consumer-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge",
                 "junit_report","tap_report","jsonl_report")]
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string_view>
bool matches(const char* name, std::string_view expected) {
    const char* value = std::getenv(name);
    return value && std::string_view(value) == expected;
}
void expect_env(cx::test::Context& c, const char* name, std::string_view expected) {
    c.check(matches(name,expected), "child fixture environment matched");
}
CX_TEST("environment", "overlay") {
    expect_env(cx_test_context,"CX_FIXTURE_MODE","local literal value");
    expect_env(cx_test_context,"CX_FIXTURE_ALIAS","local reference value");
    expect_env(cx_test_context,"CX_FIXTURE_EMPTY","");
    expect_env(cx_test_context,"CX_FIXTURE_KEEP","parent kept");
    std::ofstream("entered.txt",std::ios::app) << "overlay\n";
    std::cout << "overlay-ok";
}
CX_TEST("environment", "inherited") {
    expect_env(cx_test_context,"CX_FIXTURE_MODE","parent mode");
    expect_env(cx_test_context,"CX_FIXTURE_KEEP","parent kept");
    CX_CHECK(std::getenv("CX_FIXTURE_ALIAS") == nullptr);
    CX_CHECK(std::getenv("CX_FIXTURE_EMPTY") == nullptr);
    std::ofstream("entered.txt",std::ios::app) << "inherited\n";
    std::cout << "inherited-ok";
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            manifest=root/"cx.toml"
            base=f'''[package]
name="registered-environment"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
[[native.tests]]
label="overlay"
[native.tests.test-runner]
kind="cx-test"
name="overlay"
[native.tests.test-runner.environment]
CX_FIXTURE_MODE="local literal value"
CX_FIXTURE_ALIAS={{from="CX_FIXTURE_SOURCE"}}
CX_FIXTURE_EMPTY=""
[[native.tests]]
label="inherited"
[native.tests.test-runner]
kind="cx-test"
name="inherited"
'''
            manifest.write_text(base)
            environment={**os.environ,"CX_FIXTURE_MODE":"parent mode",
                         "CX_FIXTURE_KEEP":"parent kept","CX_FIXTURE_SOURCE":"local reference value"}
            for name in ("CX_FIXTURE_ALIAS","CX_FIXTURE_EMPTY","CX_FIXTURE_MISSING"):
                environment.pop(name,None)
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,env=environment,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                return json.loads(result.stdout)
            call("lock","--dev")
            overlay="registered-environment/overlay"
            inherited="registered-environment/inherited"
            names=["CX_FIXTURE_ALIAS","CX_FIXTURE_EMPTY","CX_FIXTURE_MODE"]
            listed=call("test","--list","--locked")
            self.assertEqual(listed["cases"][overlay]["environmentNames"],names)
            self.assertFalse((root/"entered.txt").exists())
            report=call("test","--locked","-j2")
            self.assertEqual((report["passed"],report["failed"],report["skipped"]),(2,0,0))
            for target,case,output in [(overlay,"overlay","overlay-ok"),
                                       (inherited,"inherited","inherited-ok")]:
                runner=report["unitRunners"][target]
                self.assertEqual(runner["problem"],"")
                self.assertEqual(runner["report"]["passed"],1)
                row=report["cases"][target+"/environment/"+case]["repetitions"][0]
                self.assertTrue(row["setup_completed"] and row["teardown_completed"])
                self.assertEqual(runner["report"]["tests"][0]["events"],row["events"])
                self.assertEqual(row["output"]["stdout"],output)
                self.assertTrue(any(e["kind"]=="assertion" and e["passed"] and e["source"]["line"]>0
                                    for e in row["events"]))
            settings=report["cases"][overlay+"/environment/overlay"]["contract"]["settings"]
            self.assertEqual(settings["environmentNames"],names)
            self.assertNotIn("environment",settings)
            self.assertNotIn("local literal value",json.dumps(report))
            self.assertNotIn("local reference value",json.dumps(report))
            self.assertCountEqual((root/"entered.txt").read_text().splitlines(),["overlay","inherited"])
            manifest.write_text(base+'''
[[native.tests]]
label="missing"
[native.tests.test-runner]
kind="cx-test"
name="overlay"
[native.tests.test-runner.environment]
CX_FIXTURE_ALIAS={from="CX_FIXTURE_MISSING"}
''')
            call("lock","--dev")
            listed=call("test","--list","--locked")
            self.assertEqual(listed["cases"]["registered-environment/missing"]["environmentNames"],
                             ["CX_FIXTURE_ALIAS"])
            refused=call("test","--locked","--case","registered-environment/missing","-j2",status=1)
            self.assertEqual(refused["error"]["code"],"test-runner")
            self.assertIn("inherited variable is missing",refused["error"]["message"])
            self.assertCountEqual((root/"entered.txt").read_text().splitlines(),["overlay","inherited"])
            print("actual child-local literal, inherited alias and empty values applied only to selected test; sibling inherited unchanged, names-only report, missing alias rejected before child",flush=True)


    def test_actual_registered_consumer_target_platform_selection(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-platform-consumer-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge",
                 "junit_report","tap_report","jsonl_report")]
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <fstream>
#include <iostream>
CX_TEST("platform","local") {
    std::ofstream("entered.txt",std::ios::app) << "local\n";
    CX_CHECK(true);
    std::cout << "local-target-body";
}
CX_TEST("platform","foreign") {
    std::ofstream("entered.txt",std::ios::app) << "foreign\n";
    CX_CHECK(false);
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            (root/"cx.toml").write_text(f'''[package]
name="registered-platform"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
[[native.tests]]
label="local"
[native.tests.test-runner]
kind="cx-test"
name="local"
[native.tests.test-runner.platform]
os=["linux","macos"]
arch=["x86_64"]
abi=["gnu"]
[[native.tests]]
label="foreign"
[native.tests.test-runner]
kind="cx-test"
name="foreign"
[native.tests.test-runner.platform]
os=["windows"]
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                return json.loads(result.stdout)
            call("lock","--dev")
            local="registered-platform/local"
            foreign="registered-platform/foreign"
            reason="excluded by cx-test platform os: linux"
            listed=call("test","--list","--locked")
            self.assertEqual(listed["selected"],1)
            self.assertEqual(listed["selection"][foreign],reason)
            self.assertIn(local,listed["cases"])
            self.assertNotIn(foreign,listed["cases"])
            self.assertFalse((root/"entered.txt").exists())
            report=call("test","--locked","-j2")
            self.assertEqual((report["passed"],report["failed"],report["skipped"]),(1,0,0))
            self.assertEqual(report["selection"][foreign],reason)
            self.assertEqual(set(report["unitRunners"]),{local})
            runner=report["unitRunners"][local]
            self.assertEqual(runner["problem"],"")
            row=report["cases"][local+"/platform/local"]["repetitions"][0]
            self.assertEqual(row["output"]["stdout"],"local-target-body")
            self.assertTrue(row["setup_completed"] and row["teardown_completed"])
            self.assertTrue(any(e["kind"]=="assertion" and e["passed"] and e["source"]["line"]>0
                                for e in row["events"]))
            self.assertEqual(runner["report"]["tests"][0]["events"],row["events"])
            self.assertEqual((root/"entered.txt").read_text(),"local\n")
            refused=call("test","--locked","--case",foreign,"-j2",status=1)
            self.assertEqual(refused["error"]["code"],"test-selection")
            self.assertIn(reason,json.dumps(refused))
            self.assertEqual((root/"entered.txt").read_text(),"local\n")
            print("platform selection: actual selected child trace and events, foreign excluded with no body and no phantom skip",flush=True)

    def test_actual_registered_consumer_invocation_working_directory(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-invocation-cwd-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge",
                 "junit_report","tap_report","jsonl_report")]
            for directory,text in [(root,"root"),(root/"fixtures"/"left","left"),(root/"fixtures"/"right","right")]:
                directory.mkdir(parents=True,exist_ok=True)
                (directory/"fixture.txt").write_text(text)
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <fstream>
#include <iostream>
#include <string>
CX_TEST("cwd","reads") {
    std::ifstream file("fixture.txt");
    std::string text;
    CX_REQUIRE(bool(file >> text));
    std::ofstream("entered.txt",std::ios::app) << text << '\n';
    std::cout << text;
}
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            manifest=root/"cx.toml"
            base=f'''[package]
name="registered-invocation-cwd"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
[[native.tests]]
label="left"
[native.tests.test-runner]
kind="cx-test"
working-directory="fixtures/left"
[[native.tests]]
label="right"
[native.tests.test-runner]
kind="cx-test"
working-directory="fixtures/right"
[[native.tests]]
label="default"
[native.tests.test-runner]
kind="cx-test"
'''
            manifest.write_text(base)
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                return json.loads(result.stdout)
            call("lock","--dev")
            prefix="registered-invocation-cwd/"
            listed=call("test","--list","--locked")
            self.assertEqual(listed["selected"],3)
            self.assertEqual(listed["cases"][prefix+"left"]["workingDirectory"],"fixtures/left")
            self.assertEqual(listed["cases"][prefix+"right"]["workingDirectory"],"fixtures/right")
            self.assertNotIn("workingDirectory",listed["cases"][prefix+"default"])
            self.assertFalse(any(root.rglob("entered.txt")))
            report=call("test","--locked","-j2")
            self.assertEqual((report["passed"],report["failed"],report["skipped"]),(3,0,0))
            programs=set()
            for label,directory,expected in [("left",root/"fixtures"/"left","left"),
                                                ("right",root/"fixtures"/"right","right"),("default",root,"root")]:
                target=prefix+label
                runner=report["unitRunners"][target]
                self.assertEqual(Path(runner["directory"]),directory)
                self.assertEqual(runner["problem"],"")
                programs.add(runner["program"])
                row=report["cases"][target+"/cwd/reads"]["repetitions"][0]
                self.assertEqual(row["output"]["stdout"],expected)
                self.assertTrue(row["setup_completed"] and row["teardown_completed"])
                self.assertTrue(any(e["kind"]=="assertion" and e["passed"] and e["source"]["line"]>0
                                    for e in row["events"]))
                self.assertEqual(runner["report"]["tests"][0]["events"],row["events"])
                self.assertEqual((directory/"entered.txt").read_text(),expected+"\n")
            self.assertEqual(len(programs),1)
            manifest.write_text(base+'''
[[native.tests]]
label="missing"
[native.tests.test-runner]
kind="cx-test"
working-directory="fixtures/missing"
''')
            call("lock","--dev")
            listed=call("test","--list","--locked")
            self.assertEqual(listed["cases"][prefix+"missing"]["workingDirectory"],"fixtures/missing")
            refused=call("test","--locked","--case",prefix+"missing","-j2",status=1)
            self.assertEqual(refused["error"]["code"],"test-runner")
            self.assertIn("existing ordinary directories",refused["error"]["message"])
            self.assertFalse((root/"fixtures"/"missing").exists())
            self.assertEqual((root/"entered.txt").read_text(),"root\n")
            self.assertEqual((root/"fixtures"/"left"/"entered.txt").read_text(),"left\n")
            self.assertEqual((root/"fixtures"/"right"/"entered.txt").read_text(),"right\n")
            print("per-invocation cwd: actual shared binary, distinct local fixture reads/events/markers; missing directory rejected before child",flush=True)

    def test_actual_registered_consumer_explicit_name_regex(self):
        checkout=Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="cx-registered-name-regex-") as tmp:
            root=Path(tmp)
            shutil.copytree(checkout/"support/cx/test",root/"support/cx/test")
            sources=["units.cpp"]+["support/cx/test/"+name+".cpp" for name in
                ("runner_main","unit","capture_streams","event_listener","report","merge",
                 "junit_report","tap_report","jsonl_report")]
            (root/"units.cpp").write_text(r'''#include <cx/test/runner_main.hpp>
#include <fstream>
#include <iostream>
void body(const char* name) {
    std::ofstream("entered.txt",std::ios::app) << name << '\n';
    std::cout << name;
}
CX_TEST("regex","alpha12") { body("numeric"); CX_CHECK(true); }
CX_TEST("regex","alpha.*") { body("literal"); CX_CHECK(true); }
CX_TEST("regex","beta") { body("other"); CX_CHECK(false); }
int main(int argc,char** argv) {
    return cx::test::run_main(cx::test::registry(),argc,argv,std::cout,std::cerr);
}
''')
            (root/"cx.toml").write_text(f'''[package]
name="registered-regex"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="test"
modules=false
sources={json.dumps(sources)}
[native.common]
includes=["support"]
[native.target.linux-x64]
link=["-pthread"]
[native.test-runner]
kind="cx-test"
[[native.tests]]
label="numeric"
[native.tests.test-runner]
kind="cx-test"
name-regex="^alpha[0-9]+$"
[[native.tests]]
label="literal"
[native.tests.test-runner]
kind="cx-test"
name="alpha.*"
''')
            def call(*args,status=0):
                result=subprocess.run([CX,"--json",*args,"--offline"],cwd=root,text=True,
                                      capture_output=True,timeout=180)
                self.assertEqual(result.returncode,status,result.stdout+result.stderr)
                return json.loads(result.stdout)
            call("lock","--dev")
            prefix="registered-regex/"
            listed=call("test","--list","--locked")
            self.assertEqual(listed["selected"],2)
            self.assertIn("--name-regex",listed["cases"][prefix+"numeric"]["arguments"])
            self.assertIn("--name",listed["cases"][prefix+"literal"]["arguments"])
            self.assertFalse((root/"entered.txt").exists())
            report=call("test","--locked","-j2")
            self.assertEqual((report["passed"],report["failed"],report["skipped"]),(2,0,0))
            for label,expected in [("numeric","alpha12"),("literal","alpha.%2A")]:
                target=prefix+label
                runner=report["unitRunners"][target]
                self.assertEqual(runner["problem"],"")
                row=report["cases"][target+"/regex/"+expected]["repetitions"][0]
                self.assertEqual(row["output"]["stdout"],label)
                self.assertTrue(row["setup_completed"] and row["teardown_completed"])
                self.assertTrue(any(e["kind"]=="assertion" and e["passed"] and e["source"]["line"]>0
                                    for e in row["events"]))
                self.assertEqual(runner["report"]["tests"][0]["events"],row["events"])
            self.assertCountEqual((root/"entered.txt").read_text().splitlines(),["numeric","literal"])
            override=call("test","--locked","--case",prefix+"numeric","--filter","alpha.*","-j2")
            runner=override["unitRunners"][prefix+"numeric"]
            self.assertNotIn("--name-regex",runner["arguments"])
            self.assertEqual(override["passed"],1)
            self.assertIn(prefix+"numeric/regex/alpha.%2A",override["cases"])
            self.assertCountEqual((root/"entered.txt").read_text().splitlines(),["numeric","literal","literal"])
            print("explicit regex and literal name selectors: actual captured bodies/events and CLI override of manifest regex",flush=True)

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx",type=Path,required=True)
    args,remaining=parser.parse_known_args()
    CX=str(args.cx.resolve(strict=True))
    unittest.main(argv=[__file__,*remaining])
