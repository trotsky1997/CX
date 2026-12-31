# SPDX-License-Identifier: Apache-2.0
"""Account for a killed self-invocation without claiming that exec succeeded.

The normal S40 decoder still rejects an unresolved syscall. This opt-in
secondary observation is specific to a test cancelling a copy of itself.
The archived trace stays intact and is always hashed over all events.
"""
from collections import defaultdict
from pathlib import Path
import re

if __package__:
    from .native_bootstrap_evidence import classify_processes, regular, require, traced_processes
else:
    from native_bootstrap_evidence import classify_processes, regular, require, traced_processes

LINE = re.compile(r"^\s*([1-9][0-9]*)\s+(.+)$")
CHILD = re.compile(
    r"--- SIGCHLD \{si_signo=SIGCHLD, si_code=CLD_KILLED, si_pid=([1-9][0-9]*), "
    r"si_uid=\d+, si_status=SIGKILL, si_utime=\d+(?: /\* [\d.]+ s \*/)?"
    r", si_stime=\d+(?: /\* [\d.]+ s \*/)?\} ---")
KILLED = "+++ killed by SIGKILL +++"
EXIT = "+++ exited with 0 +++"


def verified_trace(trace: Path, argv: list[str], cwd: Path, driver: Path, image: Path):
    """Join the child request, kernel kill and matching parent notification."""
    trace = regular(Path(trace).absolute(), "Native cancellation trace")
    raw = trace.read_text()
    require(raw.endswith("\n") and not re.search(r"(?:connect\(|connect resumed>).*AF_INET", raw),
            "incomplete trace or external connection")
    image = str(image)
    require(Path(image).is_absolute() and re.fullmatch(r'[ -~]+', image)
            and '"' not in image and "\\" not in image, "ambiguous image path")
    # Deliberately narrow. Quoted controls, truncated environment pointers,
    # split execs and escaped argv remain unknown, never guessed.
    escaped = re.escape('"' + image + '"')
    invocation = re.compile(
        r"execve\(" + escaped + r", \[" + escaped +
        r'((?:, "[\x20-\x21\x23-\x5b\x5d-\x7e]*")*)\], '
        r"0x[0-9a-f]+ /\* [0-9]+ vars \*/\)\s+= (0|\?)")
    attempts, notices = {}, defaultdict(list)
    events = defaultdict(list)
    successful, main, unresolved = [], None, []
    for number, line in enumerate(raw.splitlines(), 1):
        match = LINE.fullmatch(line)
        require(match, "missing process identity")
        pid, event = int(match[1]), match[2]
        events[pid].append((number, event))
        status = CHILD.fullmatch(event)
        if status:
            notices[int(status[1])].append((number, pid))
        call = invocation.fullmatch(event)
        if call:
            require(pid not in attempts, "ambiguous repeated image exec")
            args = [image, *re.findall(r', "([^"]*)"', call[1])]
            attempts[pid] = (number, args, call[2])
            if call[2] == "?":
                require(main is not None and len(args) > 1, "unresolved root launch")
                unresolved.append(pid)
                continue
            if main is None:
                require(args == [image], "unrecognized test parent")
                main = pid
        successful.append(line)

    require(main is not None and 0 < len(unresolved) <= 64, "no bounded interrupted self-exec")
    require(events[main][-1][1] == EXIT and
            sum(e.startswith("execve") for _, e in events[main]) == 1,
            "test parent was replaced or did not return success")
    # Only events already classified as interrupted are separated out. Every
    # remaining invocation, including nested tools, goes to the strict parser.
    rows = traced_processes("\n".join(successful) + "\n")
    def archived(exe, _cwd):
        # A Linux /tmp path must not follow the replay host's /private/tmp.
        path = Path(exe)
        require(path.is_absolute() and str(path) == exe and ".." not in path.parts,
                "expected an absolute archived executable")
        return path
    details, compiles, links = classify_processes(trace, argv, Path(cwd), Path(driver), raw, rows,
                                                 resolve=archived)
    require(details["tracedExitCode"] == 0 and compiles and links and
            not details["externalConnectAttempts"] and not details["catalogProbes"] and
            all(r.get("exitCode") == 0 for r in compiles + links + details["moduleScans"]),
            "unsuccessful build")
    children = details["unexpectedProcesses"]
    require(len(children) == len(attempts) - len(unresolved)
            and all(r["exe"] == image and r["argv"][0] == image for r in children)
            and children[0]["argv"] == [image] and children[0].get("exitCode") == 0,
            "unexpected process or missing parent")
    interrupted = []
    for pid in unresolved:
        number, args, _ = attempts[pid]
        history = events[pid]
        require(len(history) == 2 and history[0][0] == number and history[-1][1] == KILLED,
                "unresolved exec has other activity or no kill")
        require(len(notices[pid]) == 1 and notices[pid][0][1] == main and
                attempts[main][0] < number < history[-1][0] < notices[pid][0][0] < events[main][-1][0],
                "missing or inconsistent cancellation delivery")
        require(any(actual == args and rc == "0" and events[other][-1][1] == KILLED
                    and len(notices[other]) == 1 and notices[other][0][1] == main
                    and attempts[main][0] < start < events[other][-1][0] < notices[other][0][0] < events[main][-1][0]
                    for other, (start, actual, rc) in attempts.items()),
                "no matching completed self-exec with independently observed cancellation")
        interrupted.append({"pid": pid, "parentPid": main, "exe": image, "argv": args,
                            "execResult": "unresolved", "termination": "SIGKILL", "line": number})
    details.update(interruptedExecs=interrupted, completedLaunches=rows)
    return details, compiles, links
