# SPDX-License-Identifier: Apache-2.0
"""Exercise ELF source breakpoint hit conditions through a local DAP session."""
import argparse
from pathlib import Path
import subprocess

from cxdap_elf_source_breakpoint_cli import Session, check_stack


CHILD = r'''#include <cstdio>

extern "C" __attribute__((noinline)) int cxdap_elf_hit_site(int input) {
    volatile int result = input * 2 + 1; // Hit-condition source breakpoint
    std::printf("hit=%d\n", static_cast<int>(result));
    std::fflush(stdout);
    return result;
}

int main() {
    const int first = cxdap_elf_hit_site(2);
    const int second = cxdap_elf_hit_site(7);
    const int third = cxdap_elf_hit_site(11);
    return first == 5 && second == 15 && third == 23 ? 0 : 1;
}
'''


def compile_child(cxx, source, executable):
    source.write_text(CHILD, encoding="utf8")
    subprocess.run(
        [str(cxx), "-std=c++17", "-g", "-gdwarf-5", "-O0", "-fPIE", "-pie",
         "-o", str(executable), str(source)],
        cwd=source.parent, check=True, timeout=60)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxdap", required=True, type=Path)
    parser.add_argument("--cxx", required=True, type=Path)
    parser.add_argument("--directory", required=True, type=Path)
    parser.add_argument("--transport", choices=("stdio", "ipc"), default="stdio")
    opt = parser.parse_args()
    root = opt.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    source = root / "cxdap-elf-hit-condition.cpp"
    executable = root / "cxdap-elf-hit-condition"
    compile_child(opt.cxx.resolve(), source, executable)
    breakpoint_line = next(
        number for number, text in enumerate(CHILD.splitlines(), 1)
        if "Hit-condition source breakpoint" in text)

    session = Session(opt.cxdap.resolve(), root, opt.transport)
    try:
        initialized = session.request("initialize", {
            "adapterID": "cxdap", "clientID": "cxdap-elf-hit-condition-cli",
            "linesStartAt1": True, "columnsStartAt1": True,
            "pathFormat": "path"})
        assert initialized.get("supportsHitConditionalBreakpoints") is True, initialized
        launch = session.send("launch", {
            "program": str(executable), "cwd": str(root), "stopOnEntry": True})
        configuration = session.send("configurationDone")
        session.response(launch)
        session.response(configuration)
        entry_stop = session.event("stopped")
        assert entry_stop["reason"] == "entry", entry_stop

        bad = session.send("setBreakpoints", {
            "source": {"path": str(source)},
            "breakpoints": [{"line": breakpoint_line, "hitCondition": "two"}],
            "sourceModified": False})
        bad_response = session.wait_for(
            lambda m: m.get("type") == "response" and m.get("request_seq") == bad)
        assert bad_response.get("success") is False, bad_response

        installed = session.request("setBreakpoints", {
            "source": {"path": str(source)},
            "breakpoints": [{"line": breakpoint_line, "hitCondition": "2"}],
            "sourceModified": False})
        breakpoints = installed.get("breakpoints", [])
        assert len(breakpoints) == 1 and breakpoints[0].get("verified") is True, installed
        breakpoint_id = breakpoints[0].get("id")
        assert isinstance(breakpoint_id, int), installed

        # The entry stop gives us a stable point from which the first call can run.
        session.request("continue", {"threadId": entry_stop["threadId"]})
        stop = session.stopped()
        assert breakpoint_id in stop.get("hitBreakpointIds", []), stop
        thread, _ = check_stack(session, stop, source.resolve(), breakpoint_line)
        # The first call has already completed and the second has yet to print.
        first_output = session.wait_for(lambda message: message.get("event") == "output"
            and message.get("body", {}).get("category") == "stdout")
        assert first_output["body"]["output"] == "hit=5\n", session.observed

        # Resume through the third call. No further hit-condition stop should occur.
        session.request("continue", {"threadId": thread})
        terminal = session.wait_for(
            lambda m: m.get("type") == "event" and m.get("event") in ("stopped", "exited"),
            timeout=10)
        assert terminal.get("event") == "exited", session.observed
        assert terminal.get("body", {}).get("exitCode") == 0, terminal
        session.wait_for(lambda message: message.get("event") == "terminated")
        status = session.process.wait(timeout=10)
        assert status == 0, (status, bytes(session.stderr).decode("utf8", "replace"))
        program_output = "".join(
            message.get("body", {}).get("output", "")
            for message in session.observed
            if message.get("event") == "output" and message["body"].get("category") == "stdout")
        assert program_output == "hit=5\nhit=15\nhit=23\n", program_output
        breakpoint_stops = [
            message for message in session.observed
            if message.get("type") == "event" and message.get("event") == "stopped"
            and message.get("body", {}).get("reason") == "breakpoint"]
        assert len(breakpoint_stops) == 1, session.observed
        assert sum(message.get("event") == "continued" for message in session.observed) == 2, session.observed
    finally:
        session.close()


if __name__ == "__main__":
    main()
