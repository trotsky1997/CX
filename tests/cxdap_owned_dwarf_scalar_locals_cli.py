# SPDX-License-Identifier: Apache-2.0
"""Exercise owned ELF DWARF scalar locals through a local DAP stdio session."""
import argparse
from pathlib import Path
import platform
import subprocess
import sys

from cxdap_elf_source_breakpoint_cli import Session


CHILD = r'''#include <cstdint>

extern "C" __attribute__((noinline)) int cxdap_scalar_site(int iteration) {
    volatile std::int32_t signed_value = iteration == 1 ? -37 : -48;
    volatile std::uint32_t unsigned_value = iteration == 1 ? 4000000001u : 4000000002u;
    volatile bool bool_value = iteration == 1;
    volatile float float_value = iteration == 1 ? 1.5f : 2.5f;
    volatile double double_value = iteration == 1 ? -2.25 : -3.25;
    volatile int marker = iteration; // Scalar breakpoint
    return marker;
}

int main() {
    const int first = cxdap_scalar_site(1);
    const int second = cxdap_scalar_site(2);
    return first == 1 && second == 2 ? 0 : 1;
}
'''

EXPECTED = (
    {"signed_value": "-37", "unsigned_value": "4000000001", "bool_value": True,
     "float_value": "1.5", "double_value": "-2.25"},
    {"signed_value": "-48", "unsigned_value": "4000000002", "bool_value": False,
     "float_value": "2.5", "double_value": "-3.25"},
)


def scalar_matches(display, expected):
    value = str(display).strip().lower()
    if isinstance(expected, bool):
        return value in (("true", "1") if expected else ("false", "0"))
    if expected in ("1.5", "2.5", "-2.25", "-3.25"):
        try:
            return float(value) == float(expected)
        except ValueError:
            return False
    try:
        return int(value, 0) == int(expected)
    except ValueError:
        return False


def locals_at_stop(session, stop, source, line, expected):
    thread = stop["threadId"]
    threads = session.request("threads")["threads"]
    assert any(item["id"] == thread for item in threads), threads
    frames = session.request("stackTrace", {"threadId": thread})["stackFrames"]
    assert frames, stop
    frame = frames[0]
    assert frame["line"] == line, frame
    location = frame.get("source", {})
    recorded = location.get("path") or location.get("adapterData", {}).get("recordedPath")
    assert recorded and Path(recorded).resolve() == source, frame
    watch = session.request("evaluate", {
        "frameId": frame["id"], "expression": " signed_value ", "context": "watch",
    })
    assert scalar_matches(watch["result"], expected["signed_value"]), watch
    assert watch["variablesReference"] == 0 and watch.get("type"), watch
    seq = session.send("evaluate", {"frameId": frame["id"], "expression": "signed_value = 20"})
    rejected = session.wait_for(lambda message: message.get("type") == "response"
                               and message.get("request_seq") == seq)
    assert rejected["success"] is False, rejected
    scopes = session.request("scopes", {"frameId": frame["id"]})["scopes"]
    locals_scopes = [scope for scope in scopes if scope["name"].lower() == "locals"]
    assert len(locals_scopes) == 1, scopes
    reference = locals_scopes[0]["variablesReference"]
    assert reference > 0, locals_scopes
    variables = session.request("variables", {"variablesReference": reference})["variables"]
    for name, value in expected.items():
        matches = [item for item in variables if item["name"] == name]
        assert len(matches) == 1, (name, variables)
        item = matches[0]
        assert scalar_matches(item["value"], value), (name, value, item, variables)
        assert item.get("variablesReference", 0) == 0, item
    return reference


def require_stale_reference(session, reference):
    seq = session.send("variables", {"variablesReference": reference})
    response = session.wait_for(lambda message: message.get("type") == "response"
                                and message.get("request_seq") == seq)
    assert response.get("success") is False, response


def main():
    if sys.platform != "linux" or platform.machine().lower() not in ("x86_64", "amd64"):
        raise SystemExit("This test requires Linux x86-64")
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxdap", required=True, type=Path)
    parser.add_argument("--cxx", required=True, type=Path, help="Path to clang++")
    parser.add_argument("--directory", required=True, type=Path)
    parser.add_argument("--pie", choices=("fixed", "pie"), required=True)
    opt = parser.parse_args()
    root = opt.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    source = root / "cxdap-owned-dwarf-scalar-locals.cpp"
    program = root / "cxdap-owned-dwarf-scalar-locals"
    source.write_text(CHILD, encoding="utf8")
    line = next(i for i, text in enumerate(CHILD.splitlines(), 1) if "// Scalar breakpoint" in text)
    flags = ["-fPIE", "-pie"] if opt.pie == "pie" else ["-fno-pie", "-no-pie"]
    subprocess.run([str(opt.cxx.resolve()), "-gdwarf-4", "-O0", "-fno-omit-frame-pointer",
                    "-mno-red-zone", *flags, str(source), "-o", str(program)],
                   cwd=root.parent, timeout=30, check=True)

    session = Session(opt.cxdap.resolve(), root, "stdio")
    try:
        session.request("initialize", {"adapterID": "cxdap", "linesStartAt1": True,
                                       "columnsStartAt1": True, "pathFormat": "path", "supportsVariableType": True})
        launch = session.send("launch", {"program": str(program), "cwd": str(root), "stopOnEntry": False})
        session.wait_for(lambda message: message.get("event") == "initialized")
        breakpoints = session.request("setBreakpoints", {
            "source": {"path": str(source)}, "breakpoints": [{"line": line}]
        })["breakpoints"]
        assert len(breakpoints) == 1, breakpoints
        session.request("configurationDone")
        session.response(launch)
        first = session.stopped()
        old_reference = locals_at_stop(session, first, source, line, EXPECTED[0])
        session.request("continue", {"threadId": first["threadId"]})
        second = session.stopped()
        require_stale_reference(session, old_reference)
        new_reference = locals_at_stop(session, second, source, line, EXPECTED[1])
        assert new_reference != old_reference, (old_reference, new_reference)
        session.request("continue", {"threadId": second["threadId"]})
        exited = session.event("exited")
        assert exited["exitCode"] == 0, exited
    finally:
        session.close()


if __name__ == "__main__":
    main()
