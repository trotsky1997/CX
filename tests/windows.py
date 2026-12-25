#!/usr/bin/env python3
"""Windows integration suite. Use the native interpreter in the selected SDK."""

import json
import os
from pathlib import Path
import queue
import subprocess
import threading
import time
import unittest
import e2e

if os.name != "nt":
    raise SystemExit("Windows is required for this suite")

os.environ.update(GIT_CONFIG_NOSYSTEM="1", GIT_CONFIG_GLOBAL="NUL",
                  GIT_TERMINAL_PROMPT="0", PYTHONDONTWRITEBYTECODE="1", PYTHONUTF8="1")
PortableTests = e2e.LinuxTests


class WindowsTests(unittest.TestCase):
    setUp = PortableTests.setUp
    cmd = PortableTests.cmd
    data = PortableTests.data
    save = PortableTests.save

    def test_68_windows_argv_and_stdio(self):
        self.cmd("init","words")
        self.save("src/main.cpp",r'''#include <cstdio>
#include <cstring>
#include <windows.h>
#include <shellapi.h>
int main(){
    int n=0;
    auto args=CommandLineToArgvW(GetCommandLineW(),&n);
    if(!args)return 3;
    for(int i=1;i<n;++i){
        char s[2048]{};
        if(!WideCharToMultiByte(CP_UTF8,0,args[i],-1,s,sizeof s,nullptr,nullptr))return 4;
        std::fwrite(s,1,std::strlen(s)+1,stdout);
    }
    LocalFree(args);
    std::fprintf(stderr,"error");
    return std::getchar()=='Z'?7:8;
}
''')
        values = ["", "plain", "two words", 'a"b', "seven\\", "a b\\\\", "雪花", "--json", "x & y"]
        for options in ([],["--timeout","15"],["--sandbox","--timeout","15"]):
            run = self.cmd("--json","run",*options,"--",*values,stdin="Z",status=7)
            record = json.loads(run.stdout)
            self.assertEqual(record["exitCode"],7)
            self.assertEqual(record["stdout"].split("\0"),values+[""])
            self.assertEqual(record["stderr"],"error")

    def test_69_windows_job_tree_timeout(self):
        self.cmd("init","expiry")
        self.save("src/main.cpp",r'''#include <windows.h>
#include <cstdio>
#include <string>
int main(int n,char**){
    if(n==2){
        Sleep(2500);
        auto f=std::fopen("escaped.marker","wb");
        if(f)std::fclose(f);
        return 0;
    }
    wchar_t path[4096]{};
    if(!GetModuleFileNameW(nullptr,path,4096))return 2;
    std::wstring cmd=L"\""+std::wstring(path)+L"\" child";
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION p{};
    if(!CreateProcessW(path,cmd.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&startup,&p))return 3;
    CloseHandle(p.hThread); CloseHandle(p.hProcess);
    std::fclose(std::fopen("started.marker","wb"));
    Sleep(60000);
}
''')
        self.cmd("build")
        result=self.data("run","--timeout","1",status=124)
        self.assertTrue((self.cwd/"started.marker").exists())
        self.assertEqual(result["exitCode"],124)
        self.assertIn("cx[timeout]",result["stderr"])
        time.sleep(2.25)
        self.assertFalse((self.cwd/"escaped.marker").exists())

    def test_70_windows_runtime_checks(self):
        self.cmd("init","san","--lib")
        self.save("tests/answer.cpp",
                  "int main(int n,char**){int *p=new int[n];p[n]=123;delete[] p;}\n")
        r=self.data("test","--asan","--ubsan",status=1)
        self.assertEqual(r["measurement"]["compiler"]["family"],"clang")
        self.assertIn("heap-buffer-overflow",json.dumps(r["cases"]))
        self.save("tests/answer.cpp",
                  "#include <climits>\nint main(int n,char**){volatile int x=INT_MAX;return x+n;}\n")
        r=self.data("test","--ubsan",status=1)
        self.assertIn("signed integer overflow",json.dumps(r["cases"]))
        self.save("tests/answer.cpp","int main(){}\n")
        self.assertEqual(self.data("test","--asan","--ubsan")["passed"],1)
        self.assertIn("ThreadSanitizer",self.data("test","--tsan",status=1)["error"]["message"])
        self.assertEqual(self.data("test","--asan","--compiler","gcc",status=1)["error"]["code"],"safety")
        self.save("cx.safety.toml",'[safety]\nbounds="runtime"\n')
        self.assertEqual(self.data("test")["measurement"]["compiler"]["family"],"clang")

    def test_71_windows_control(self):
        self.cmd("init","control")
        with subprocess.Popen([e2e.CX,"check","--watch","--json"],cwd=self.cwd,env=self.env,
                              stdout=subprocess.PIPE,stderr=subprocess.DEVNULL,text=True) as proc:
            messages=queue.Queue()
            def pump():
                for line in proc.stdout:
                    messages.put(json.loads(line))
            def event():
                return messages.get(timeout=50)
            def signal(operation):
                result=self.data("dev", "watch","--control",proc.pid,operation)
                self.assertEqual(result["format"],"cx-watch-control/1")
                self.assertTrue(result["ok"])
            threading.Thread(target=pump,daemon=True).start()
            try:
                self.assertTrue(event()["ok"])
                signal("pause")
                self.assertEqual(event()["status"],"paused")
                self.save("src/main.cpp","int main(){broken;}\n")
                signal("retry")
                self.assertFalse(event()["ok"])
                signal("stop")
                proc.wait(timeout=30)
            finally:
                if proc.poll() is None:
                    proc.terminate()
                    proc.wait(timeout=12)
        self.data("dev", "watch","--control",proc.pid,"retry",status=1)

    def test_72_windows_junctions(self):
        self.cmd("init","junction")
        store=self.cwd/".cx"
        store.mkdir(exist_ok=True)
        private=self.save("hidden/file","private")
        junction=store/"native"
        self.cmd("/d","/c","mklink","/J",junction,private.parent,
                 tool=Path(os.environ["SystemRoot"])/"System32/cmd.exe")
        try:
            self.cmd("clean",status=1)
            self.assertEqual(private.read_text(),"private")
            self.assertTrue(junction.is_dir())
        finally:
            junction.rmdir()
        self.assertEqual(private.read_text(),"private")
        other=self.save("hidden/unchanged.cpp","int x( ) {return 1;}")
        path=self.cwd/"src/nested"
        path.symlink_to(other.parent,target_is_directory=True)
        self.cmd("fmt")
        self.assertEqual(other.read_text(),"int x( ) {return 1;}")

    def test_73_windows_asan_fuzz(self):
        self.cmd("init","random","--lib")
        self.save("fuzz/seed.cpp",
                  '#include <cstdint>\n#include <cstddef>\nextern "C" int LLVMFuzzerTestOneInput('
                  'const uint8_t* p, size_t n){return n&&p[0]==9?0:0;}\n')
        result=self.data("dev", "fuzz","--runs","20","--seed","1234","--asan")
        self.assertEqual(result["failed"],0)
        self.assertIn("Done 20 runs",json.dumps(result["cases"]))


    def test_coff_objects_exceptions_and_registration(self):
        # Nested groups must retain static initialization even when the
        # constructor's translation unit exports no referenced symbol.
        self.save("cx.toml", '[workspace]\ndefault="main"\n[workspace.members]\n'
                  'main="app"\nengine="engine"\nleaf="leaf"\n')
        def package(directory, name, kind, sources, dependency=None):
            deps = f'[dependencies]\n{dependency}="workspace"\n' if dependency else ""
            flags = ["-Wl,--gc-sections"] * 2100 if kind == "app" else []
            self.save(directory + "/cx.toml",
                      f'[package]\nname="{name}"\n{deps}[native]\nkind="{kind}"\n'
                      f'sources={json.dumps(sources)}\nlink={json.dumps(flags)}\n'
                      'reproducible=true\n[native.release]\nflags=["-O2","-g0"]\n')
        package("leaf", "leaf", "objects", ["leaf/loop.cpp", "leaf/start.cpp"])
        package("engine", "engine", "objects", ["engine/run.cpp"], "leaf")
        package("app", "main", "app", ["app/main.cpp"], "engine")
        self.save("leaf/loop.cpp", "void fail(){throw 41;}\n")
        self.save("leaf/start.cpp", "extern int ready;\n"
                  "namespace {struct Start { Start(){++ready;} } start;}\n")
        self.save("engine/run.cpp",
                  "void fail(); extern int unwound;\n"
                  "struct S { ~S(){++unwound;} };\n"
                  "void run(){S s; try {fail();} catch(int i){throw i+1;} }\n")
        self.save("app/main.cpp",
                  "int ready, unwound; void run();\n"
                  "int main(){try {run();} catch(int x){"
                  "return !(x==42 && ready==1 && unwound==1);} return 2;}\n")
        families = ["gcc", "clang"]
        if os.environ.get("CX_CXC"):
            self.env["CX_CXC"] = os.environ["CX_CXC"]
            families.append("cxc")
        for family in families:
            with self.subTest(compiler=family):
                options = ["--compiler", family, "--release"]
                self.cmd("run", *options)
                record = self.data("build", *options)
                self.assertEqual(record["linkStatus"]["engine"], "cached")
                self.assertEqual(record["linkStatus"]["main"], "cached")
                link = record["links"]["main"]
                index = link.index(record["outputs"]["engine"])
                self.assertEqual(link[index-1], "-Wl,--whole-archive")
                self.assertEqual(link[index+1], "-Wl,--no-whole-archive")
                self.assertEqual(record["links"]["engine"][1], "rcsD")
                self.assertFalse(list((self.cwd/".cx").rglob("*.rsp")))

    def test_74_large_native_link(self):
        self.save("main.cpp","int main() {return 0;}\n")
        self.save("cx.toml",'[package]\nname="long_link"\n[native]\nkind="app"\n'
             'sources=["main.cpp"]\nlink='+json.dumps(["-Wl,--gc-sections"]*2100)+"\n")
        for family in ("gcc","clang"):
            self.cmd("run","--compiler",family)
            state=self.data("build","--compiler",family)
            self.assertEqual(state["linkStatus"]["long_link"],"cached")
            self.assertFalse(list((self.cwd/".cx").rglob("*.rsp")))


if __name__ == "__main__":
    unittest.main(verbosity=2)
